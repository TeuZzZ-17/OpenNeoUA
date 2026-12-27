from map_editor.core.ldf_model import LdfDocument, dumps_ldf, loads_ldf
from .test_special_objects import app, win  # noqa: F401 (pytest fixtures)


def test_filter_roundtrip_and_vanilla_default():
    doc = LdfDocument(mw=9, mh=9)
    assert 'filter' not in dumps_ldf(doc)
    assert loads_ldf(dumps_ldf(doc)).lvl_info['filter'] == ''
    doc.lvl_info['filter'] = 'Filters/My Snow.pal'
    text = dumps_ldf(doc)
    restored = loads_ldf(text)
    assert restored.lvl_info['filter'] == 'Filters/My Snow.pal'
    assert dumps_ldf(restored) == text
    text = text.replace('filter = Filters/My Snow.pal', 'FILTER = filters\\test.pal ; comment')
    restored = loads_ldf(text)
    assert restored.lvl_info['filter'] == 'filters/test.pal'
    assert restored.lvl_info['sky'] == doc.lvl_info['sky']


def test_level_info_filter_row(app, win):
    panel = win.level_panel
    assert 'OpenNeoUA only' in panel.filter_marker.toolTip()
    assert win.doc.lvl_info['filter'] == '' and panel.filter_value() == ''
    if panel.filter_box.count() > 1:
        panel.filter_box.setCurrentIndex(1)
        panel.filter_box.activated.emit(1)
        assert win.doc.lvl_info['filter'].startswith('Filters/')
        assert win.doc.lvl_info['filter'] in dumps_ldf(win.doc)
    # A path that is not in the list is kept, not dropped.
    panel.filter_box.setEditText('Filters\\Missing.pal')
    panel.filter_box.lineEdit().editingFinished.emit()
    assert win.doc.lvl_info['filter'] == 'Filters/Missing.pal'
    win._rebuild_level_panel()
    assert win.level_panel.filter_value() == 'Filters/Missing.pal'
    win.level_panel.filter_box.setCurrentIndex(0)
    win.level_panel.filter_box.activated.emit(0)
    assert 'filter' not in dumps_ldf(win.doc)
