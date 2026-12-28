import os
import unittest
from unittest.mock import patch

os.environ.setdefault("QT_QPA_PLATFORM", "offscreen")

from PySide6.QtCore import QPoint, QPointF, Qt
from PySide6.QtGui import QWheelEvent
from PySide6.QtTest import QTest
from PySide6.QtWidgets import QApplication, QAbstractScrollArea, QSizePolicy

from studio.ui.shell import TOOL_OPTIONS, StartupToolSelector, _ToolCard


# The cards follow TOOL_OPTIONS: the tests never repeat that order by hand.
KEYS = [option.key for option in TOOL_OPTIONS]
DEFAULT = KEYS.index("model_editor")


class StartupToolSelectorTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.app = QApplication.instance() or QApplication([])

    def setUp(self):
        # Resource validation has its own tests; these check tool navigation.
        validation = patch("studio.ui.shell.ResourcesPanel.apply", return_value=object())
        validation.start()
        self.addCleanup(validation.stop)

    def _shown_dialog(self):
        dialog = StartupToolSelector()
        self.addCleanup(dialog.close)
        dialog.show()
        self.app.processEvents()
        return dialog

    def test_one_card_per_workspace_and_model_editor_by_default(self):
        dialog = self._shown_dialog()

        self.assertEqual(len(set(KEYS)), len(KEYS))
        self.assertTrue(all(option.description for option in TOOL_OPTIONS))
        self.assertEqual(len(dialog.tool_list.findChildren(_ToolCard)), len(KEYS))
        self.assertEqual(dialog.selected_tool(), "model_editor")

    def test_tool_card_is_clickable(self):
        dialog = self._shown_dialog()

        cards = dialog.tool_list.findChildren(_ToolCard)
        QTest.mouseClick(cards[0], Qt.MouseButton.LeftButton)
        self.assertEqual(dialog.selected_tool(), KEYS[0])

    def test_all_workspace_cards_fit_without_vertical_scrolling(self):
        dialog = self._shown_dialog()

        panel = dialog.tool_list
        cards = panel.findChildren(_ToolCard)
        # The panel height is fixed around its cards, so every workspace is
        # visible at once and can never overflow the available space.
        self.assertNotIsInstance(panel, QAbstractScrollArea)
        self.assertEqual(
            panel.sizePolicy().verticalPolicy(), QSizePolicy.Policy.Fixed)
        self.assertGreaterEqual(
            panel.height(), sum(card.height() for card in cards))

    def test_wheel_over_card_and_panel_moves_selection_within_bounds(self):
        dialog = self._shown_dialog()

        cards = dialog.tool_list.findChildren(_ToolCard)
        self._send_wheel(cards[0], -120)
        self.assertEqual(dialog.selected_tool(), KEYS[DEFAULT + 1])
        for _ in KEYS:
            self._send_wheel(dialog.tool_list, 120)
        self.assertEqual(dialog.selected_tool(), KEYS[0])
        for _ in KEYS:
            self._send_wheel(dialog.tool_list, -120)
        self.assertEqual(dialog.selected_tool(), KEYS[-1])

    def test_w_s_navigate_with_focus_on_cards_and_buttons(self):
        dialog = self._shown_dialog()

        cards = dialog.tool_list.findChildren(_ToolCard)
        cards[0].setFocus()
        QTest.keyClick(cards[0], Qt.Key.Key_S)
        self.assertEqual(dialog.selected_tool(), KEYS[DEFAULT + 1])

        dialog.open_button.setFocus()
        QTest.keyClick(dialog.open_button, Qt.Key.Key_W)
        self.assertEqual(dialog.selected_tool(), KEYS[DEFAULT])

    def test_enter_opens_the_wheel_selected_workspace_not_the_focused_card(self):
        dialog = self._shown_dialog()

        cards = dialog.tool_list.findChildren(_ToolCard)
        cards[0].setFocus()
        self._send_wheel(cards[0], -120)
        QTest.keyClick(cards[0], Qt.Key.Key_Return)
        self.app.processEvents()
        self.assertEqual(dialog.result(), dialog.DialogCode.Accepted)
        self.assertEqual(dialog.selected_tool(), KEYS[DEFAULT + 1])

    @staticmethod
    def _send_wheel(widget, delta):
        position = QPointF(widget.rect().center())
        global_position = QPointF(widget.mapToGlobal(widget.rect().center()))
        event = QWheelEvent(
            position, global_position, QPoint(), QPoint(0, delta),
            Qt.MouseButton.NoButton, Qt.KeyboardModifier.NoModifier,
            Qt.ScrollPhase.NoScrollPhase, False)
        QApplication.sendEvent(widget, event)


if __name__ == "__main__":
    unittest.main()
