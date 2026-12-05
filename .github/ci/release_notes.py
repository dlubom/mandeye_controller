import argparse
import re
import subprocess
from pathlib import Path

VERSION = r"[0-9]+\.[0-9]+(?:\.[0-9]+)?"


def cmake_version(contents):
    assignments = re.findall(r"^[ \t]*set[ \t]*\([ \t]*MANDEYE_VERSION\b([^)]*)\)", contents, re.M)
    if len(assignments) == 1 and (version := re.fullmatch(rf'"({VERSION})"', assignments[0].strip())):
        return version[1]
    raise ValueError("CMakeLists.txt must define one numeric MANDEYE_VERSION.")


def sections(changelog):
    blocks = re.split(r"^##[ \t]+([^\n]+)$", changelog, flags=re.M)
    result = {}
    for heading, body in zip(blocks[1::2], blocks[2::2]):
        match = re.fullmatch(r"\[([^\]]+)\](?: - .+)?", heading.strip())
        if match:
            name = match[1]
            if name in result:
                raise ValueError(f"Duplicate [{name}] heading in CHANGELOG.md.")
            result[name] = body.strip("\n")
    return result


def bullets(body):
    return {entry.strip() for entry in re.findall(r"^[-*][ \t]+(\S.*)$", body, re.M)}


def check_pr(before, after, version):
    old = sections(before)
    new = sections(after)
    if "Unreleased" not in new:
        raise ValueError("Add an [Unreleased] section to CHANGELOG.md.")
    pending = bullets(old.get("Unreleased", ""))
    if version not in old and version in new:
        release_notes(after, version, f"v{version}")
        if pending - bullets(new[version]):
            raise ValueError(f"Carry every pending entry from Unreleased into [{version}].")
        return
    if bullets(new["Unreleased"]) - pending:
        return
    raise ValueError("Add a new bullet under [Unreleased], or ask a maintainer for the no-changelog label.")


def release_notes(changelog, version, tag):
    if tag != f"v{version}":
        raise ValueError(f"Tag {tag} must match MANDEYE_VERSION ({version}).")
    notes = sections(changelog)
    if "Unreleased" not in notes or bullets(notes["Unreleased"]):
        raise ValueError("Move the Unreleased entries into the version section before tagging.")
    latest = next((name for name in notes if re.fullmatch(VERSION, name)), None)
    if latest != version or not bullets(notes[version]):
        raise ValueError(f"CHANGELOG.md must start its release history with a nonempty [{version}] section.")
    return notes[version].strip() + "\n"


def main():
    parser = argparse.ArgumentParser(description="Check Mandeye changelog entries and extract release notes.")
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--base", help="Git revision used to compare a pull request")
    mode.add_argument("--tag", help="Release tag to validate against CMake and the changelog")
    args = parser.parse_args()

    try:
        version = cmake_version(Path("CMakeLists.txt").read_text(encoding="utf-8"))
        changelog = Path("CHANGELOG.md").read_text(encoding="utf-8")
        if args.base:
            before = subprocess.check_output(
                ["git", "show", f"{args.base}:CHANGELOG.md"], encoding="utf-8"
            )
            check_pr(before, changelog, version)
        else:
            print(release_notes(changelog, version, args.tag), end="")
    except (OSError, ValueError, subprocess.CalledProcessError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
