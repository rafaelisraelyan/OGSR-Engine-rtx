////////////////////////////////////////////////////////////////////////////
//	Module 		: game_graph_inline.h
//	Created 	: 18.02.2003
//  Modified 	: 13.11.2003
//	Author		: Dmitriy Iassenev
//	Description : Game graph inline functions
////////////////////////////////////////////////////////////////////////////

#pragma once

#include <cstdlib>
#include <cstring>
#include <cmath>
#include <cstddef>

[[noreturn]] inline void h1_graph_fatal(const char* message)
{
    Msg("FATAL: %s", message);
    std::abort();
}

// Validate the serialized format, not the in-memory CHeader (which owns a map).
// All offsets below are checked as integers before a pointer is formed.
IC CGameGraph::CGameGraph(const IReader& _stream)
{
    IReader& stream = const_cast<IReader&>(_stream);
    constexpr size_t fixedHeader = sizeof(u8) + sizeof(_GRAPH_ID) +
        2 * sizeof(u32) + sizeof(xrGUID) + sizeof(u8);
    if (stream.tell() > stream.length() || stream.elapsed() < fixedHeader)
        h1_graph_fatal("game graph header truncated");

    const auto* data = static_cast<const u8*>(stream.pointer());
    const size_t length = stream.elapsed();
    if (data[0] < XRAI_VERSION_ALLOWED || data[0] > XRAI_CURRENT_VERSION)
        h1_graph_fatal("unsupported game graph version");

    size_t pos = fixedHeader;
    const u8 levelCount = data[fixedHeader - 1];
    bool seenLevels[256]{};
    auto skipString = [&]()
    {
        if (pos >= length)
            h1_graph_fatal("game graph level string truncated");
        const auto* terminator = static_cast<const u8*>(std::memchr(data + pos, 0, length - pos));
        if (!terminator)
            h1_graph_fatal("game graph level string truncated");
        pos = static_cast<size_t>(terminator - data) + 1;
    };
    auto take = [&](size_t bytes)
    {
        if (bytes > length - pos)
            h1_graph_fatal("game graph level header truncated");
        const size_t previous = pos;
        pos += bytes;
        return previous;
    };
    for (u32 i = 0; i < levelCount; ++i)
    {
        skipString();
        take(sizeof(Fvector));
        const u8 id = data[take(sizeof(_LEVEL_ID))];
        if (seenLevels[id])
            h1_graph_fatal("duplicate game graph level id");
        seenLevels[id] = true;
        skipString();
        take(sizeof(xrGUID));
    }

    m_header.load(&stream);
    if (stream.elapsed() != length - pos)
        h1_graph_fatal("game graph header length mismatch");

    const u64 vc = header().vertex_count();
    const u64 ec = header().edge_count();
    const u64 dc = header().death_point_count();
    if (!vc || !levelCount)
        h1_graph_fatal("empty game graph");
    const u64 edgeBegin = vc * sizeof(CVertex);
    const u64 deathBegin = edgeBegin + ec * sizeof(CEdge);
    const u64 crossBegin = deathBegin + dc * sizeof(CLevelPoint);
    const u64 payloadSize = stream.elapsed();
    if (crossBegin > payloadSize)
        h1_graph_fatal("game graph payload truncated");
    const auto* payload = static_cast<const u8*>(stream.pointer());
    const auto* nodes = reinterpret_cast<const CVertex*>(payload);

    auto validSection = [](u64 offset, u64 count, u64 stride, u64 first, u64 last)
    {
        // A zero-length list need not carry a meaningful serialized offset.
        return !count || (offset >= first && offset <= last &&
            (offset - first) % stride == 0 && count <= (last - offset) / stride);
    };

    for (u32 i = 0; i < vc; ++i)
    {
        const CVertex& v = nodes[i];
        if (!seenLevels[v.level_id()])
            h1_graph_fatal("invalid level id in game graph");
        if (!validSection(v.edge_offset(), v.edge_count(), sizeof(CEdge), edgeBegin, deathBegin))
            h1_graph_fatal("game graph edge section out of bounds");
        if (!validSection(v.death_point_offset(), v.death_point_count(), sizeof(CLevelPoint), deathBegin, crossBegin))
            h1_graph_fatal("game graph death point section out of bounds");
        for (u32 j = 0; j < v.edge_count(); ++j)
        {
            CEdge edge;
            std::memcpy(&edge, payload + v.edge_offset() + j * sizeof(CEdge), sizeof(edge));
            if (edge.vertex_id() >= vc)
                h1_graph_fatal("invalid game graph edge vertex id");
        }
    }

    // set_current_level() walks one size-prefixed cross table per sorted LEVEL_MAP entry.
    // The on-disk size includes its u32 prefix, as in the existing traversal.
    u64 cursor = crossBegin;
    u32 levelNodes[256]{};
    for (const auto& level : header().levels())
    {
        u32 tableSize = 0;
        if (payloadSize - cursor < sizeof(tableSize))
            h1_graph_fatal("game graph cross table size truncated");
        std::memcpy(&tableSize, payload + cursor, sizeof(tableSize));
        constexpr size_t prefixAndHeader = sizeof(u32) + sizeof(CGameLevelCrossTable::CHeader);
        if (tableSize < prefixAndHeader || tableSize > payloadSize - cursor)
            h1_graph_fatal("game graph cross table out of bounds");
        CGameLevelCrossTable::CHeader tableHeader;
        std::memcpy(&tableHeader, payload + cursor + sizeof(u32), sizeof(tableHeader));
        if (tableHeader.version() < XRAI_VERSION_ALLOWED || tableHeader.version() > XRAI_CURRENT_VERSION ||
            tableHeader.game_vertex_count() != vc ||
            tableHeader.level_vertex_count() > (tableSize - prefixAndHeader) / sizeof(CGameLevelCrossTable::CCell))
            h1_graph_fatal("invalid game graph cross table header");
        levelNodes[level.first] = tableHeader.level_vertex_count();
        for (u32 j = 0; j < tableHeader.level_vertex_count(); ++j)
        {
            CGameLevelCrossTable::CCell cell;
            std::memcpy(&cell, payload + cursor + prefixAndHeader + u64(j) * sizeof(cell), sizeof(cell));
            // Preserve the existing invalid-vertex sentinel for disconnected cells.
            if (cell.game_vertex_id() != _GRAPH_ID(-1) &&
                (cell.game_vertex_id() >= vc || nodes[cell.game_vertex_id()].level_id() != level.first))
                h1_graph_fatal("invalid cross table game vertex id");
        }
        cursor += tableSize;
    }
    for (u32 i = 0; i < vc; ++i)
    {
        const CVertex& v = nodes[i];
        const u32 count = levelNodes[v.level_id()];
        if (v.level_vertex_id() >= count)
            h1_graph_fatal("game graph level vertex out of bounds");
        for (u32 j = 0; j < v.death_point_count(); ++j)
        {
            CLevelPoint point;
            std::memcpy(&point, payload + v.death_point_offset() + j * sizeof(point), sizeof(point));
            if (point.level_vertex_id() >= count)
                h1_graph_fatal("game graph death point vertex out of bounds");
        }
    }

    Msg("CGameGraph load started...");
    m_nodes = const_cast<CVertex*>(nodes);
    m_current_level_some_vertex_id = _GRAPH_ID(-1);
    m_enabled.assign(header().vertex_count(), true);
    m_cross_tables = reinterpret_cast<u32*>(const_cast<u8*>(payload + crossBegin));
    m_current_level_cross_table = nullptr;
}

IC CGameGraph::~CGameGraph()
{
    xr_delete(m_current_level_cross_table);
}

IC const CGameGraph::CHeader& CGameGraph::header() const { return (m_header); }

IC bool CGameGraph::mask(const svector<_LOCATION_ID, GameGraph::LOCATION_TYPE_COUNT>& M, const _LOCATION_ID E[GameGraph::LOCATION_TYPE_COUNT]) const
{
    for (int i = 0; i < GameGraph::LOCATION_TYPE_COUNT; ++i)
        if ((M[i] != E[i]) && (255 != M[i]))
            return (false);
    return (true);
}

IC bool CGameGraph::mask(const _LOCATION_ID M[GameGraph::LOCATION_TYPE_COUNT], const _LOCATION_ID E[GameGraph::LOCATION_TYPE_COUNT]) const
{
    for (int i = 0; i < GameGraph::LOCATION_TYPE_COUNT; ++i)
        if ((M[i] != E[i]) && (255 != M[i]))
            return (false);
    return (true);
}

IC float CGameGraph::distance(const _GRAPH_ID tGraphID0, const _GRAPH_ID tGraphID1) const
{
    const_iterator i, e;
    begin(tGraphID0, i, e);
    for (; i != e; ++i)
        if (value(tGraphID0, i) == tGraphID1)
            return (edge_weight(i));
    R_ASSERT2(false, "There is no proper graph point neighbour!");
    return (_GRAPH_ID(-1));
}

IC bool CGameGraph::accessible(u32 const vertex_id) const
{
    VERIFY(valid_vertex_id(vertex_id));
    return valid_vertex_id(vertex_id) && m_enabled[vertex_id];
}

IC void CGameGraph::accessible(u32 const vertex_id, bool value) const
{
    VERIFY(valid_vertex_id(vertex_id));
    m_enabled[vertex_id] = value;
}

IC bool CGameGraph::valid_vertex_id(u32 const vertex_id) const { return (m_nodes && vertex_id < header().vertex_count()); }

IC void CGameGraph::begin(u32 const vertex_id, const_iterator& start, const_iterator& end) const
{
    const CVertex* object = vertex(vertex_id);
    if (!object->edge_count())
    {
        // Keep empty iterator ranges subtractable without forming an invalid pointer.
        static const CEdge empty{};
        start = end = &empty;
        return;
    }
    start = reinterpret_cast<const CEdge*>(reinterpret_cast<const u8*>(m_nodes) + object->edge_offset());
    end = start + object->edge_count();
}

IC const CGameGraph::_GRAPH_ID& CGameGraph::value(u32 const vertex_id, const_iterator& i) const { return (i->vertex_id()); }

IC const float& CGameGraph::edge_weight(const_iterator i) const { return (i->distance()); }

IC const CGameGraph::CVertex* CGameGraph::vertex(u32 const vertex_id) const
{
#ifdef CRASH_ON_INVALID_VERTEX_ID
    ASSERT_FMT(valid_vertex_id(vertex_id), "invalid vertex_id %u", vertex_id);
    return (m_nodes + vertex_id);
#else
    return (valid_vertex_id(vertex_id)) ? (m_nodes + vertex_id) : (m_nodes + header().vertex_count() - 1);
#endif
}

IC const u8& CGameGraph::CHeader::version() const { return (m_version); }

IC GameGraph::_LEVEL_ID GameGraph::CHeader::level_count() const
{
    VERIFY((u32)m_levels.size() < (u32(1) << (8 * sizeof(GameGraph::_LEVEL_ID))));
    return ((GameGraph::_LEVEL_ID)m_levels.size());
}

IC const GameGraph::_GRAPH_ID& GameGraph::CHeader::vertex_count() const { return (m_vertex_count); }

IC const u32& GameGraph::CHeader::edge_count() const { return (m_edge_count); }

IC const u32& GameGraph::CHeader::death_point_count() const { return (m_death_point_count); }

IC const GameGraph::LEVEL_MAP& GameGraph::CHeader::levels() const { return (m_levels); }

IC const GameGraph::SLevel& GameGraph::CHeader::level(const _LEVEL_ID& id) const
{
    LEVEL_MAP::const_iterator I = levels().find(id);
    if (I == levels().end())
    {
        h1_graph_fatal("there is no specified level id in the game graph");
    }
    return ((*I).second);
}

IC const GameGraph::SLevel& GameGraph::CHeader::level(LPCSTR level_name) const
{
    LEVEL_MAP::const_iterator I = levels().begin();
    LEVEL_MAP::const_iterator E = levels().end();
    for (; I != E; ++I)
        if (!xr_strcmp((*I).second.name(), level_name))
            return ((*I).second);

    h1_graph_fatal("there is no specified level name in the game graph");
}

IC const GameGraph::SLevel* GameGraph::CHeader::level(LPCSTR level_name, bool) const
{
    LEVEL_MAP::const_iterator I = levels().begin();
    LEVEL_MAP::const_iterator E = levels().end();
    for (; I != E; ++I)
        if (!xr_strcmp((*I).second.name(), level_name))
            return (&(*I).second);

    return (0);
}

IC const xrGUID& CGameGraph::CHeader::guid() const { return (m_guid); }

IC const Fvector& GameGraph::CVertex::level_point() const { return (tLocalPoint); }

IC const Fvector& GameGraph::CVertex::game_point() const { return (tGlobalPoint); }

IC GameGraph::_LEVEL_ID GameGraph::CVertex::level_id() const { return (tLevelID); }

IC u32 GameGraph::CVertex::level_vertex_id() const { return (tNodeID); }

IC const u8* GameGraph::CVertex::vertex_type() const { return (tVertexTypes); }

IC const u8& GameGraph::CVertex::edge_count() const { return (tNeighbourCount); }

IC const u8& GameGraph::CVertex::death_point_count() const { return (tDeathPointCount); }

IC const u32& GameGraph::CVertex::edge_offset() const { return (dwEdgeOffset); }

IC const u32& GameGraph::CVertex::death_point_offset() const { return (dwPointOffset); }

IC const GameGraph::_GRAPH_ID& GameGraph::CEdge::vertex_id() const { return (m_vertex_id); }

IC const float& GameGraph::CEdge::distance() const { return (m_path_distance); }

IC void CGameGraph::begin_spawn(u32 const vertex_id, const_spawn_iterator& start, const_spawn_iterator& end) const
{
    const CVertex* object = vertex(vertex_id);
    if (!object->death_point_count())
    {
        static const CLevelPoint empty{};
        start = end = &empty;
        return;
    }
    start = (const_spawn_iterator)((u8*)m_nodes + object->death_point_offset());
    end = start + object->death_point_count();
}

IC void CGameGraph::set_invalid_vertex(_GRAPH_ID& vertex_id) const
{
    vertex_id = _GRAPH_ID(-1);
    VERIFY(!valid_vertex_id(vertex_id));
}

IC GameGraph::_GRAPH_ID CGameGraph::vertex_id(const CGameGraph::CVertex* vertex) const
{
    VERIFY(valid_vertex_id(_GRAPH_ID(vertex - m_nodes)));
    return (_GRAPH_ID(vertex - m_nodes));
}

IC const GameGraph::_GRAPH_ID& CGameGraph::current_level_vertex() const
{
    VERIFY(valid_vertex_id(m_current_level_some_vertex_id));
    return (m_current_level_some_vertex_id);
}

IC void GameGraph::SLevel::load(IReader* reader)
{
    reader->r_stringZ(m_name);
    reader->r_fvector3(m_offset);
    reader->r(&m_id, sizeof(m_id));
    reader->r_stringZ(m_section);
    reader->r(&m_guid, sizeof(m_guid));
}

IC void GameGraph::SLevel::save(IWriter* writer)
{
    writer->w_stringZ(m_name);
    writer->w_fvector3(m_offset);
    writer->w(&m_id, sizeof(m_id));
    writer->w_stringZ(m_section);
    writer->w(&m_guid, sizeof(m_guid));
}

IC void GameGraph::CHeader::load(IReader* reader)
{
    reader->r(&m_version, sizeof(m_version));
    reader->r(&m_vertex_count, sizeof(m_vertex_count));
    reader->r(&m_edge_count, sizeof(m_edge_count));
    reader->r(&m_death_point_count, sizeof(m_death_point_count));
    reader->r(&m_guid, sizeof(m_guid));

    u32 level_count = reader->r_u8();

    m_levels.clear();
    for (u32 i = 0; i < level_count; ++i)
    {
        SLevel l_tLevel;
        l_tLevel.load(reader);
        m_levels.insert(std::make_pair(l_tLevel.id(), l_tLevel));
    }
}

IC void GameGraph::CHeader::save(IWriter* writer)
{
    writer->w(&m_version, sizeof(m_version));
    writer->w(&m_vertex_count, sizeof(m_vertex_count));
    writer->w(&m_edge_count, sizeof(m_edge_count));
    writer->w(&m_death_point_count, sizeof(m_death_point_count));
    writer->w(&m_guid, sizeof(m_guid));

    VERIFY(m_levels.size() < u32((1) << (8 * sizeof(u8))));
    writer->w_u8((u8)m_levels.size());

    LEVEL_MAP::iterator I = m_levels.begin();
    LEVEL_MAP::iterator E = m_levels.end();
    for (; I != E; ++I)
        (*I).second.save(writer);
}

IC void CGameGraph::set_current_level(u32 const level_id)
{
    xr_delete(m_current_level_cross_table);
    const u8* current_cross_table = reinterpret_cast<const u8*>(m_cross_tables);
    GameGraph::LEVEL_MAP::const_iterator I = header().levels().begin();
    GameGraph::LEVEL_MAP::const_iterator E = header().levels().end();
    for (; I != E; ++I)
    {
        u32 tableSize;
        std::memcpy(&tableSize, current_cross_table, sizeof(tableSize));
        if (level_id != (*I).first)
        {
            current_cross_table += tableSize;
            continue;
        }

        m_current_level_cross_table = xr_new<CGameLevelCrossTable>(current_cross_table + sizeof(u32), tableSize);
        break;
    }

    if (!m_current_level_cross_table)
        h1_graph_fatal("missing game graph cross table for level");

    m_current_level_some_vertex_id = _GRAPH_ID(-1);
    for (_GRAPH_ID i = 0, n = header().vertex_count(); i < n; ++i)
    {
        if (level_id != vertex(i)->level_id())
            continue;

        m_current_level_some_vertex_id = i;
        break;
    }

    if (!valid_vertex_id(m_current_level_some_vertex_id))
        h1_graph_fatal("game graph has no vertex for selected level");
}

IC const CGameLevelCrossTable& CGameGraph::cross_table() const
{
    VERIFY(m_current_level_cross_table);
    return (*m_current_level_cross_table);
}