"""Второй вариант Cu. Изменён только геометрический порог по calibrate.json."""
if __package__:
    from . import detail
else:
    import detail


def apply(s):
    a = 'float occupied=smoothstep(-.031,.153,cut);'
    b = '''// Сохраняем площадь и массу по столбцам до уточнения вблизи R18.
    float occupied=smoothstep(-.031,.153,cut-(.043+.033*sparse));'''
    return detail._sub(detail.apply(s),a,b)
