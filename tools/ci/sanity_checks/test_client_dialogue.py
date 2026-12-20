"""Focused tests for the delegated dialogue method check."""

from __future__ import annotations

import unittest

from tools.ci import check_client_dialogue as dialogue


CLASSES = {
    "DftFst": {"defaultTalkWithA_001"},
    "DftWil": {"defaultTalkWithB_001"},
    "Etc0a0": {"processEvent000", "processEvent140_1"},
}
ACTORS = {"GRIDANIA": "DftFst", "ULDAH": "DftWil"}
ZONE = """
actor = bahamut.defaultActor.GRIDANIA,
talk =
{
    A = 'defaultTalkWithA_001',
    ["B'b"] = { actor = bahamut.defaultActor.ULDAH, eventName = 'defaultTalkWithB_001' },
%s
},
"""


class ClientDialogueTests(unittest.TestCase):
    def zone(self, entry: str) -> list[str]:
        return dialogue.check_default_actions("zone.lua", ZONE % entry, CLASSES, ACTORS)

    def test_talk_entry_must_exist_on_the_class_it_delegates_to(self) -> None:
        self.assertEqual(self.zone(""), [])
        self.assertEqual(
            self.zone("C = 'defaultTalkWithB_001',"),
            ["zone.lua:7: DftFst has no method defaultTalkWithB_001"],
        )
        self.assertEqual(
            self.zone("C = makeTalk(),"), ["zone.lua:7: unreadable talk entry"]
        )

    def test_script_literal_must_exist_on_a_named_class(self) -> None:
        def check(body: str) -> list[str]:
            text = "local quest = Quest:new(bahamut.quest.side.Q)\n" + body
            return dialogue.check_script(
                "q.lua", text, CLASSES, ACTORS, {"side.Q": "Etc0a0"}, set()
            )

        self.assertEqual(check("go('processEvent000', 'processEvent140_')"), [])
        self.assertEqual(
            check("go('processEvent001') -- 'processEvent002'"),
            ["q.lua:2: Etc0a0 has no method processEvent001"],
        )

    def test_snapshot_keeps_names_and_parents_only(self) -> None:
        registry = {
            "scripts": {
                "quest/base": {"classes": ["Base"], "methods": ["a"], "requires": []},
                "quest/x": {
                    "classes": ["X"],
                    "methods": ["b"],
                    "requires": ["/Quest/Base"],
                },
                "widget/y": {"classes": ["Y"], "methods": ["c"], "requires": []},
            }
        }
        self.assertEqual(
            dialogue.snapshot_from_registry(registry),
            {
                "Base": {"inherits": [], "methods": ["a"]},
                "X": {"inherits": ["Base"], "methods": ["b"]},
            },
        )


if __name__ == "__main__":
    unittest.main()
