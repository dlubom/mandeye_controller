import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "ci"))
from release_notes import check_pr, cmake_version, release_notes

UNRELEASED = "## [Unreleased]\n\n### Fixed\n- Keep scans on the data disk.\n"
HISTORY = "\n## [0.82] - 2026-11-07\n\n- Add Livox Mid-360L support.\n"
RELEASE = "## [Unreleased]\n\n## [0.83] - 2026-12-05\n\n### Fixed\n- Keep scans on the data disk.\n"


class ReleaseNotesTests(unittest.TestCase):
    def test_reads_version_from_cmake(self):
        self.assertEqual(cmake_version('set (MANDEYE_VERSION "0.83")\n'), "0.83")
        for second in ('"0.84"', '"dev"', '${OTHER_VERSION}'):
            with self.subTest(second=second), self.assertRaises(ValueError):
                cmake_version(f'set(MANDEYE_VERSION "0.83")\nset(MANDEYE_VERSION {second})\n')

    def test_new_unreleased_entry_satisfies_pr(self):
        check_pr(HISTORY, UNRELEASED + HISTORY, "0.83")

    def test_reordering_entries_does_not_satisfy_pr(self):
        another = "- Preserve device settings.\n"
        heading, entry = UNRELEASED.rsplit("- ", 1)
        with self.assertRaisesRegex(ValueError, "Unreleased"):
            check_pr(UNRELEASED + another + HISTORY, heading + another + "- " + entry + HISTORY, "0.83")

    def test_editing_old_release_does_not_satisfy_pr(self):
        with self.assertRaisesRegex(ValueError, "Unreleased"):
            check_pr(UNRELEASED + HISTORY, UNRELEASED + HISTORY + "- Changed old notes.\n", "0.83")

    def test_preparing_matching_release_satisfies_pr(self):
        check_pr(UNRELEASED + HISTORY, RELEASE + HISTORY, "0.83")
        with self.assertRaises(ValueError):
            check_pr(UNRELEASED + HISTORY, RELEASE + HISTORY, "0.84")
        with self.assertRaisesRegex(ValueError, "Carry every pending entry"):
            check_pr(UNRELEASED + HISTORY, RELEASE.replace("Keep scans on the data disk.", "A new note.") + HISTORY, "0.83")

    def test_release_notes_include_only_the_matching_section(self):
        self.assertEqual(
            release_notes(RELEASE + HISTORY, "0.83", "v0.83"),
            "### Fixed\n- Keep scans on the data disk.\n",
        )

    def test_release_requires_matching_tag_and_completed_notes(self):
        for changelog, version, tag in (
            (RELEASE + HISTORY, "0.83", "v0.82"),
            (HISTORY, "0.83", "v0.83"),
            (UNRELEASED + HISTORY + RELEASE.split("\n\n", 1)[1], "0.83", "v0.83"),
            (RELEASE + RELEASE, "0.83", "v0.83"),
            (RELEASE.replace("- Keep scans on the data disk.", ""), "0.83", "v0.83"),
            (RELEASE + HISTORY, "0.82", "v0.82"),
        ):
            with self.subTest(version=version, tag=tag, changelog=changelog):
                with self.assertRaises(ValueError):
                    release_notes(changelog, version, tag)


if __name__ == "__main__":
    unittest.main()
