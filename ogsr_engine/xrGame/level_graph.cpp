////////////////////////////////////////////////////////////////////////////
//	Module 		: level_graph.cpp
//	Created 	: 02.10.2001
//  Modified 	: 11.11.2003
//	Author		: Oles Shihkovtsov, Dmitriy Iassenev
//	Description : Level graph
////////////////////////////////////////////////////////////////////////////

#include "stdafx.h"
#include "level_graph.h"
#include "profiler.h"

#include <cstdlib>
#include <cmath>
#include <limits>

[[noreturn]] static void h1_graph_fatal(const char* message)
{
    Msg("FATAL: %s", message);
    std::abort();
}

LPCSTR LEVEL_GRAPH_NAME = "level.ai";

CLevelGraph::CLevelGraph()
{
    sh_debug->create("editor\\wire"); // sh_debug->create("debug\\ai_nodes", "$null");
    string_path file_name;
    FS.update_path(file_name, "$level$", LEVEL_GRAPH_NAME);
    m_reader = FS.r_open(file_name);
    if (!m_reader)
        h1_graph_fatal("level.ai is missing");
    if (m_reader->length() < sizeof(CHeader))
        h1_graph_fatal("level.ai is truncated");

    // m_header & data
    m_header = (CHeader*)m_reader->pointer();

    size_t node_size = 0;
    u32 invalidLink = 0;
    switch (header().version())
    {
    case XRAI_VERSION_SOC:
    case XRAI_VERSION_PRIQUEL: node_size = sizeof(NodeCompressedSOC); invalidLink = NodeCompressedSOC::LINK_MASK; break;
    case XRAI_VERSION_CS_COP: node_size = sizeof(NodeCompressedCS_COP); invalidLink = NodeCompressedCS_COP::LINK_MASK; break;
    case XRAI_VERSION_BORSHT: node_size = sizeof(NodeCompressedBORSHT); invalidLink = NodeCompressedBORSHT::LINK_MASK; break;
    case XRAI_VERSION_BORSHT_BIG: node_size = sizeof(NodeCompressedBORSHT_BIG); invalidLink = NodeCompressedBORSHT_BIG::LINK_MASK; break;
    case XRAI_VERSION_SKYLOADER: node_size = sizeof(NodeCompressedSKYLOADER); invalidLink = NodeCompressedSKYLOADER::LINK_MASK; break;
    default: h1_graph_fatal("unsupported level.ai version");
    }
    if (!header().vertex_count() || header().vertex_count() > invalidLink ||
        header().vertex_count() > (m_reader->length() - sizeof(CHeader)) / node_size)
        h1_graph_fatal("level.ai payload or vertex count is invalid");

    const auto& box = header().box();
    const float cell = header().cell_size(), height = header().factor_y();
    if (!std::isfinite(cell) || cell <= 0.f || !std::isfinite(height) || height <= 0.f ||
        !std::isfinite(box.min.x) || !std::isfinite(box.min.y) || !std::isfinite(box.min.z) ||
        !std::isfinite(box.max.x) || !std::isfinite(box.max.y) || !std::isfinite(box.max.z) ||
        box.min.x > box.max.x || box.min.y > box.max.y || box.min.z > box.max.z)
        h1_graph_fatal("invalid level.ai geometry header");
    const double rows = (double(box.max.z) - box.min.z) / cell + EPS_L + 1.5;
    const double columns = (double(box.max.x) - box.min.x) / cell + EPS_L + 1.5;
    // vertex_position uses signed integer intermediates; keep the packed grid representable.
    if (!std::isfinite(rows) || !std::isfinite(columns) || rows < 1.0 || columns < 1.0 ||
        rows * columns >= double((std::numeric_limits<int>::max)()) ||
        65535.0 * (double(box.max.y) - box.min.y) / height >= double((std::numeric_limits<int>::max)()))
        h1_graph_fatal("level.ai grid dimensions out of range");
    m_reader->advance(sizeof(CHeader));
    m_nodes = xr_new<CVertexStorage>(m_reader, header().vertex_count(), static_cast<xrAI_Versions>(header().version()));
    m_row_length = iFloor((header().box().max.z - header().box().min.z) / header().cell_size() + EPS_L + 1.5f);
    m_column_length = iFloor((header().box().max.x - header().box().min.x) / header().cell_size() + EPS_L + 1.5f);
    // Older formats retain their original all-ones no-link sentinel after conversion.
    for (const CVertex* node = m_nodes->begin(); node != m_nodes->end(); ++node)
    {
        for (int direction = 0; direction < 4; ++direction)
        {
            const u32 link = node->link(direction);
            if (link >= header().vertex_count() && link != invalidLink && link != NodeCompressed::LINK_MASK)
                h1_graph_fatal("level.ai vertex link out of bounds");
        }
    }
    m_access_mask.assign(header().vertex_count(), true);
    unpack_xz(vertex_position(header().box().max), m_max_x, m_max_z);

#ifdef DEBUG
    m_current_level_id = -1;
    m_current_actual = false;
    m_current_center = Fvector().set(flt_max, flt_max, flt_max);
    m_current_radius = Fvector().set(flt_max, flt_max, flt_max);
#endif
}

CLevelGraph::~CLevelGraph()
{
    xr_delete(m_nodes);
    FS.r_close(m_reader);
}

u32 CLevelGraph::vertex(const Fvector& position) const
{
    CLevelGraph::CPosition _node_position;
    vertex_position(_node_position, position);
    float min_dist = flt_max;
    u32 selected;
    set_invalid_vertex(selected);
    for (u32 i = 0; i < header().vertex_count(); ++i)
    {
        float dist = distance(i, position);
        if (dist < min_dist)
        {
            min_dist = dist;
            selected = i;
        }
    }

    VERIFY(valid_vertex_id(selected));
    return (selected);
}

u32 CLevelGraph::vertex(u32 current_node_id, const Fvector& position) const
{
    START_PROFILE("Level_Graph::find vertex")
    Device.Statistic->AI_Node.Begin();

    if (valid_vertex_position(position))
    {
        // so, our position is inside the level graph bounding box
        if (valid_vertex_id(current_node_id) && inside(vertex(current_node_id), position))
        {
            // so, our node corresponds to the position
            Device.Statistic->AI_Node.End();
            return (current_node_id);
        }

        // so, our node doesn't correspond to the position
        // try to search it with O(logN) time algorithm
        u32 _vertex_id = vertex_id(position);
        if (valid_vertex_id(_vertex_id))
        {
            // so, there is a node which corresponds with x and z to the position
            bool ok = true;
            if (valid_vertex_id(current_node_id))
            {
                {
                    CVertex const& vertex = *this->vertex(current_node_id);
                    for (u32 i = 0; i < 4; ++i)
                    {
                        if (vertex.link(i) == _vertex_id)
                        {
                            Device.Statistic->AI_Node.End();
                            return (_vertex_id);
                        }
                    }
                }
                {
                    CVertex const& vertex = *this->vertex(_vertex_id);
                    for (u32 i = 0; i < 4; ++i)
                    {
                        if (vertex.link(i) == current_node_id)
                        {
                            Device.Statistic->AI_Node.End();
                            return (_vertex_id);
                        }
                    }
                }

                float y0 = vertex_plane_y(current_node_id, position.x, position.z);
                float y1 = vertex_plane_y(_vertex_id, position.x, position.z);
                bool over0 = position.y > y0;
                bool over1 = position.y > y1;
                float y_dist0 = position.y - y0;
                float y_dist1 = position.y - y1;
                if (over0)
                {
                    if (over1)
                    {
                        if (y_dist1 - y_dist0 > 1.f)
                            ok = false;
                        else
                            ok = true;
                    }
                    else
                    {
                        if (y_dist0 - y_dist1 > 1.f)
                            ok = false;
                        else
                            ok = true;
                    }
                }
                else
                {
                    ok = true;
                }
            }
            if (ok)
            {
                Device.Statistic->AI_Node.End();
                return (_vertex_id);
            }
        }
    }

    if (!valid_vertex_id(current_node_id))
    {
        // so, we do not have a correct current node
        // performing very slow full search
        const u32 id = vertex(position);
        VERIFY(valid_vertex_id(id));
        Device.Statistic->AI_Node.End();
        return (id);
    }

    u32 new_vertex_id = guess_vertex_id(current_node_id, position);
    if (new_vertex_id != current_node_id)
        return (new_vertex_id);

    // so, our position is outside the level graph bounding box
    // or
    // there is no node for the current position
    // try to search the nearest one iteratively
    SContour _contour;
    Fvector point;
    u32 best_vertex_id = current_node_id;
    contour(_contour, current_node_id);
    nearest(point, position, _contour);
    float best_distance_sqr = position.distance_to_sqr(point);
    const_iterator i, e;
    begin(current_node_id, i, e);
    for (; i != e; ++i)
    {
        u32 level_vertex_id = value(current_node_id, i);
        if (!valid_vertex_id(level_vertex_id))
            continue;

        contour(_contour, level_vertex_id);
        nearest(point, position, _contour);
        float distance_sqr = position.distance_to_sqr(point);
        if (best_distance_sqr > distance_sqr)
        {
            best_distance_sqr = distance_sqr;
            best_vertex_id = level_vertex_id;
        }
    }

    Device.Statistic->AI_Node.End();
    return (best_vertex_id);

    STOP_PROFILE
}

u32 CLevelGraph::vertex_id(const Fvector& position) const
{
    //VERIFY2(valid_vertex_position(position), make_string("invalid position for CLevelGraph::vertex_id specified: [%f][%f][%f]", VPUSH(position)));

    CPosition _vertex_position = vertex_position(position);
    CVertex* B = m_nodes->begin();
    CVertex* E = m_nodes->end();
    CVertex* I = std::lower_bound(B, E, _vertex_position.xz());
    if ((I == E) || ((*I).position().xz() != _vertex_position.xz()))
        return (u32(-1));

    u32 best_vertex_id = u32(I - B);
    float y = vertex_plane_y(best_vertex_id, position.x, position.z);
    for (++I; I != E; ++I)
    {
        if ((*I).position().xz() != _vertex_position.xz())
            break;

        u32 new_vertex_id = u32(I - B);
        float _y = vertex_plane_y(new_vertex_id, position.x, position.z);
        if (y <= position.y)
        {
            // so, current node is under the specified position
            if (_y <= position.y)
            {
                // so, new node is under the specified position
                if (position.y - _y < position.y - y)
                {
                    // so, new node is closer to the specified position
                    y = _y;
                    best_vertex_id = new_vertex_id;
                }
            }
        }
        else
            // so, current node is over the specified position
            if (_y <= position.y)
            {
                // so, new node is under the specified position
                y = _y;
                best_vertex_id = new_vertex_id;
            }
            else
                // so, new node is over the specified position
                if (_y - position.y < y - position.y)
                {
                    // so, new node is closer to the specified position
                    y = _y;
                    best_vertex_id = new_vertex_id;
                }
    }

    return (best_vertex_id);
}

static const int max_guess_vertex_count = 4;

u32 CLevelGraph::guess_vertex_id(u32 const& current_vertex_id, Fvector const& position) const
{
    VERIFY(valid_vertex_id(current_vertex_id));

    CPosition vertex_position;
    if (valid_vertex_position(position))
        vertex_position = this->vertex_position(position);
    else
        vertex_position = vertex(current_vertex_id)->position();

    u32 x, z;
    unpack_xz(vertex_position, x, z);

    SContour vertex_contour;
    contour(vertex_contour, current_vertex_id);
    Fvector best_point;
    float result_distance = nearest(best_point, position, vertex_contour);
    u32 result_vertex_id = current_vertex_id;

    CVertex const* B = m_nodes->begin();
    CVertex const* E = m_nodes->end();
    u32 start_x = (u32)_max(0, int(x) - max_guess_vertex_count);
    u32 stop_x = _min(max_x(), x + (u32)max_guess_vertex_count);
    u32 start_z = (u32)_max(0, int(z) - max_guess_vertex_count);
    u32 stop_z = _min(max_z(), z + (u32)max_guess_vertex_count);
    for (u32 i = start_x; i <= stop_x; ++i)
    {
        for (u32 j = start_z; j <= stop_z; ++j)
        {
            u32 test_xz = i * m_row_length + j;
            CVertex const* I = std::lower_bound(B, E, test_xz);
            if (I == E)
                continue;

            if ((*I).position().xz() != test_xz)
                continue;

            u32 best_vertex_id = u32(I - B);
            contour(vertex_contour, best_vertex_id);
            float best_distance = nearest(best_point, position, vertex_contour);
            for (++I; I != E; ++I)
            {
                if ((*I).position().xz() != test_xz)
                    break;

                u32 vertex_id = u32(I - B);
                Fvector point;
                contour(vertex_contour, vertex_id);
                float distance = nearest(point, position, vertex_contour);
                if (distance >= best_distance)
                    continue;

                best_point = point;
                best_distance = distance;
                best_vertex_id = vertex_id;
            }

            if (_abs(best_point.y - position.y) >= 3.f)
                continue;

            if (result_distance <= best_distance)
                continue;

            result_distance = best_distance;
            result_vertex_id = best_vertex_id;
        }
    }

    return (result_vertex_id);
}
