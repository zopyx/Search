#!/usr/bin/env python3
"""Source invariants for peek Mission Control paths without a runtime consumer."""

from pathlib import Path
import re
import unittest


MAIN = Path(__file__).resolve().parents[1] / "src" / "main.c"


def function_source(name: str, next_name: str) -> str:
    text = MAIN.read_text(encoding="utf-8")
    match = re.search(rf"static void {re.escape(name)}\([^;]*?\)\s*\{{", text)
    if match is None:
        raise AssertionError(f"definition not found: {name}")
    start = match.start()
    end_match = re.search(
        rf"\nstatic \w+ {re.escape(next_name)}\([^;]*?\)\s*\{{", text[start:]
    )
    if end_match is None:
        raise AssertionError(f"definition not found: {next_name}")
    end = start + end_match.start()
    return text[start:end]


class PeekMissionSourceTests(unittest.TestCase):
    def test_async_nested_peek_attaches_to_and_origins_from_current_top(self):
        # A create callback can arrive after another child made its parent
        # non-top. Both links must use the current top, not that stale parent.
        body = function_source("link_peek_open_from_peek", "link_peek_dismiss_active")
        self.assertIn("Peek *top = tab->peek_top != NULL ? tab->peek_top : parent;", body)
        self.assertIn(
            "link_peek_create(app, tab, top, (WebKitWebView *)top->view, uri)",
            body,
        )
        self.assertNotIn(
            "link_peek_create(app, tab, top, (WebKitWebView *)parent->view, uri)",
            body,
        )


if __name__ == "__main__":
    unittest.main()
