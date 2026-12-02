#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Touch contacts delivered to the fullscreen navigation handle."""
import sys
import unittest
from pathlib import Path
from unittest.mock import Mock

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "session"))
from navigation import Gdk, HandleTouch


class NavigationTouchTest(unittest.TestCase):
    def setUp(self):
        self.navigation = Mock()
        self.touch = HandleTouch(self.navigation)

    def send(self, kind, contact, x=64, y=20):
        event = Mock(type=kind, x=x, y=y)
        event.get_event_sequence.return_value = contact
        self.touch.event(None, event)

    def test_tap_navigates_only_on_release(self):
        self.send(Gdk.EventType.TOUCH_BEGIN, 1)
        self.navigation.go_home.assert_not_called()
        self.send(Gdk.EventType.TOUCH_END, 1, 66, 21)
        self.navigation.go_home.assert_called_once_with()
        self.navigation.swipe.assert_not_called()

    def test_cancel_during_swipe(self):
        self.send(Gdk.EventType.TOUCH_BEGIN, 1)
        self.send(Gdk.EventType.TOUCH_UPDATE, 1, 64, -40)
        self.send(Gdk.EventType.TOUCH_CANCEL, 1)
        self.send(Gdk.EventType.TOUCH_END, 1, 64, -40)
        self.assertEqual(self.navigation.mock_calls, [])

    def test_second_contact_cancels_both_lift_orders(self):
        for first, last in ((1, 2), (2, 1)):
            with self.subTest(first=first):
                self.send(Gdk.EventType.TOUCH_BEGIN, 1)
                self.send(Gdk.EventType.TOUCH_UPDATE, 1, 64, -40)
                self.send(Gdk.EventType.TOUCH_BEGIN, 2, 125, 20)
                self.send(Gdk.EventType.TOUCH_END, first)
                self.send(Gdk.EventType.TOUCH_END, last)
                self.assertEqual(self.navigation.mock_calls, [])
        self.send(Gdk.EventType.TOUCH_BEGIN, 3)
        self.send(Gdk.EventType.TOUCH_UPDATE, 3, 64, -40)
        self.navigation.swipe.assert_not_called()
        self.send(Gdk.EventType.TOUCH_END, 3, 64, -60)
        self.navigation.swipe.assert_called_once_with(0, -80)


if __name__ == "__main__":
    unittest.main()
