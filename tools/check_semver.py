#!/usr/bin/env python3
"""Check the public API against the last release, per semantic versioning.

Compares every public declaration of include/graphlib (namespace detail aside)
with the last vX.Y.Z tag, then compiles that release's examples against the
current headers. Fails when

  - something a user could rely on is gone or changed, unless the version in
    CMakeLists.txt is a new major one;
  - the version was bumped since the tag, but by less than the changes need.

This is about source code: the library is static, so the ABI may change. Not
seen: changes of behavior or default values, types that stop being copyable, and
new overloads that make a call ambiguous.

Usage: tools/check_semver.py [--base TAG]   (pip install -r tools/requirements-ci.txt; needs clang++)
"""

import argparse
import concurrent.futures
import os
import pathlib
import re
import shutil
import subprocess
import sys
import tarfile
import tempfile
from dataclasses import dataclass, field

from clang.cindex import (
    AccessSpecifier,
    AvailabilityKind,
    CursorKind,
    Index,
    TokenKind,
    TranslationUnit,
)

ROOT = pathlib.Path(__file__).resolve().parent.parent
CLANG = os.environ.get("CLANGXX", "clang++")

# Reported changes that were reviewed and are none for users: {line as printed: why}.
# Empty it once the next release is tagged, not before: until then they are still changes.
ACCEPTED: dict[str, str] = {}

RECORDS = {CursorKind.CLASS_DECL, CursorKind.STRUCT_DECL}
METHODS = {CursorKind.CXX_METHOD, CursorKind.CONSTRUCTOR, CursorKind.CONVERSION_FUNCTION}
TEMPLATES = {
    CursorKind.FUNCTION_TEMPLATE,
    CursorKind.CLASS_TEMPLATE,
    CursorKind.CLASS_TEMPLATE_PARTIAL_SPECIALIZATION,
    CursorKind.TYPE_ALIAS_TEMPLATE_DECL,
    CursorKind.CONCEPT_DECL,
}
ACCESS = {AccessSpecifier.PROTECTED: 1, AccessSpecifier.PRIVATE: 2}  # else public: 0


@dataclass(frozen=True)
class Function:
    params: tuple[str, ...]
    required: int  # parameters without a default
    result: str
    const: bool = False
    static: bool = False
    virtual: bool = False
    pure: bool = False
    final: bool = False
    access: int = 0
    explicit: bool = False
    constexpr: bool = False

    def accepts_calls_of(self, old: "Function") -> bool:
        if old.virtual and (not self.virtual or self.params != old.params):
            return False  # overrides in user classes would no longer override
        return (
            self.params[: len(old.params)] == old.params
            and self.required <= old.required
            and self.result == old.result
            and (self.const or not old.const)
            and self.static == old.static
            and self.access <= old.access
            and self.explicit <= old.explicit
            and self.constexpr >= old.constexpr
        )

    def __str__(self) -> str:
        shown = [p if i < self.required else p + " = ..." for i, p in enumerate(self.params)]
        return f"({', '.join(shown)}){' const' if self.const else ''} -> {self.result}"


@dataclass
class Record:
    bases: list[str] = field(default_factory=list)
    fields: list[tuple[str, str]] = field(default_factory=list)  # public, in order
    aggregate: bool = True
    final: bool = False


@dataclass
class Api:
    functions: dict[str, set[Function]] = field(default_factory=dict)
    records: dict[str, Record] = field(default_factory=dict)
    # Everything compared by its text: aliases, constants, enumerators, macros, headers, templates.
    others: dict[str, str] = field(default_factory=dict)


def is_final(cursor) -> bool:
    return any(c.kind == CursorKind.CXX_FINAL_ATTR for c in cursor.get_children())


def is_constexpr(cursor) -> bool:
    for t in cursor.get_tokens():
        if t.spelling in ("(", "=", "{"):
            break
        if t.spelling in ("constexpr", "consteval"):
            return True
    return False


def parameter_type(param) -> str:
    """Without a top-level const, which callers do not see."""
    canonical = param.type.get_canonical()
    if not canonical.is_const_qualified():
        return canonical.spelling
    if canonical.spelling.endswith("*const"):
        return canonical.spelling.removesuffix("const").rstrip()
    return canonical.spelling.removeprefix("const ")


def function_of(cursor) -> Function:
    params = list(cursor.get_arguments())
    defaults = [any(t.spelling == "=" for t in p.get_tokens()) for p in params]
    return Function(
        params=tuple(map(parameter_type, params)),
        required=len(params) - sum(defaults),
        result=cursor.result_type.get_canonical().spelling,
        const=cursor.is_const_method(),
        static=cursor.is_static_method(),
        virtual=cursor.is_virtual_method(),
        pure=cursor.is_pure_virtual_method(),
        final=is_final(cursor),
        access=ACCESS.get(cursor.access_specifier, 0),
        explicit=cursor.kind == CursorKind.CONSTRUCTOR and cursor.is_explicit_method(),
        constexpr=is_constexpr(cursor),
    )


def visit(cursor, scope: str, api: Api, headers: pathlib.Path) -> None:
    for c in cursor.get_children():
        if c.location.file is None or not pathlib.Path(c.location.file.name).is_relative_to(headers):
            continue
        if c.kind == CursorKind.FRIEND_DECL:  # operators are API, befriended functions are not
            for f in c.get_children():
                if f.kind == CursorKind.FUNCTION_DECL and f.spelling.startswith("operator"):
                    api.functions.setdefault(scope + f.spelling, set()).add(function_of(f))
            continue
        if c.access_specifier == AccessSpecifier.PRIVATE and not (
            c.kind == CursorKind.CXX_METHOD and c.is_virtual_method()
        ):
            continue
        if c.semantic_parent != c.lexical_parent:
            continue  # the definition of a member that its class already declared
        name = scope + c.spelling
        kind = c.kind
        if kind == CursorKind.NAMESPACE:
            if c.spelling not in ("detail", ""):
                visit(c, f"{name}::", api, headers)
        elif kind in RECORDS:
            if c.is_definition():
                visit_record(c, name, api, headers)
        elif kind == CursorKind.FUNCTION_DECL or kind in METHODS:
            if c.availability != AvailabilityKind.NOT_AVAILABLE:  # = delete
                api.functions.setdefault(name, set()).add(function_of(c))
        elif kind == CursorKind.ENUM_DECL:
            api.others[f"enum {name}"] = c.enum_type.get_canonical().spelling
            for e in c.get_children():
                if e.kind == CursorKind.ENUM_CONSTANT_DECL:
                    api.others[f"{name}::{e.spelling}"] = str(e.enum_value)
        elif kind in (CursorKind.TYPE_ALIAS_DECL, CursorKind.TYPEDEF_DECL):
            api.others[name] = c.underlying_typedef_type.get_canonical().spelling
        elif kind == CursorKind.VAR_DECL:
            constant = "constexpr " if is_constexpr(c) else ""
            api.others[name] = constant + c.type.get_canonical().spelling
        elif kind == CursorKind.NAMESPACE_ALIAS:
            api.others[name] = "namespace alias"
        elif kind in TEMPLATES:
            text = " ".join(t.spelling for t in c.get_tokens() if t.kind != TokenKind.COMMENT)
            if kind == CursorKind.FUNCTION_TEMPLATE:
                text = text.split(" { ")[0].rstrip("; ")  # the body may change
                api.others[f"template {name}: {text}"] = ""  # overloads stand side by side
            else:
                api.others[f"template {name}"] = text


def visit_record(c, name: str, api: Api, headers: pathlib.Path) -> None:
    record = Record()
    has_constructor = False
    for m in c.get_children():
        has_constructor |= m.kind == CursorKind.CONSTRUCTOR or (
            m.kind == CursorKind.FUNCTION_TEMPLATE and m.spelling.partition("<")[0] == c.spelling
        )
        if m.kind == CursorKind.CXX_BASE_SPECIFIER:
            if m.access_specifier == AccessSpecifier.PUBLIC:
                record.bases.append(m.type.get_canonical().spelling)
        elif m.kind == CursorKind.CXX_FINAL_ATTR:
            record.final = True
        elif m.kind == CursorKind.FIELD_DECL:
            if m.access_specifier == AccessSpecifier.PUBLIC:
                record.fields.append((m.spelling, m.type.get_canonical().spelling))
            else:
                record.aggregate = False
                if m.access_specifier == AccessSpecifier.PROTECTED:
                    api.others[f"{name}::{m.spelling}"] = m.type.get_canonical().spelling
        elif m.kind == CursorKind.CONSTRUCTOR or (
            m.kind == CursorKind.CXX_METHOD and m.is_virtual_method()
        ):
            record.aggregate = False
        elif m.kind == CursorKind.USING_DECLARATION:
            names = "".join(t.spelling for t in m.get_tokens()).removeprefix("using").split("::")
            if names[-1] in names[:-1]:  # inherited constructors, public wherever this stands
                api.others[f"{name}: constructors of {'::'.join(names[:-1])}"] = ""
            elif m.access_specifier != AccessSpecifier.PRIVATE:
                api.others[f"{name}: using {'::'.join(names)}"] = ""
    if not has_constructor:
        implicit = Function(params=(), required=0, result="void")
        api.functions[f"{name}::{c.spelling}"] = {implicit}
    api.records[name] = record
    visit(c, f"{name}::", api, headers)


def parse(names: list[str], include: pathlib.Path, flags: list[str]) -> TranslationUnit:
    source = "".join(f'#include "{n}"\n' for n in names)
    tu = Index.create().parse(
        "api.cpp",
        args=["-std=c++20", f"-I{include}", *flags],
        unsaved_files=[("api.cpp", source)],
        options=TranslationUnit.PARSE_SKIP_FUNCTION_BODIES
        | TranslationUnit.PARSE_DETAILED_PROCESSING_RECORD,
    )
    errors = [str(d) for d in tu.diagnostics if d.severity >= 3]
    if errors:
        sys.exit("check_semver: the headers do not parse:\n  " + "\n  ".join(errors[:10]))
    return tu


def read_api(include: pathlib.Path, flags: list[str]) -> Api:
    """The API of every header below `include`/graphlib."""
    headers = include / "graphlib"
    names = sorted(str(h.relative_to(include)) for h in headers.rglob("*.hpp"))
    tu = parse(names, include, flags)
    api = Api()
    umbrella = "graphlib/graphlib.hpp"
    if umbrella in names:
        alone = parse([umbrella], include, flags)  # kept: the includes refer to it
        for i in alone.get_includes():
            if pathlib.Path(i.include.name).is_relative_to(headers) and i.depth > 1:
                header = pathlib.Path(i.include.name).relative_to(include)
                api.others[f"<{umbrella}> includes {header}"] = ""
    for n in names:
        api.others[f"header <{n}>"] = ""
    for c in tu.cursor.get_children():
        if c.kind == CursorKind.MACRO_DEFINITION and c.spelling.startswith("GRAPHLIB_"):
            if c.location.file and pathlib.Path(c.location.file.name).is_relative_to(headers):
                api.others[f"macro {c.spelling}"] = ""
    visit(tu.cursor, "", api, headers)
    return api


def inherits(api: Api, name: str, f: Function) -> bool:
    """Whether a base class of the member `name` declares the virtual `f` overrides."""
    owner, _, method = name.rpartition("::")
    for base in api.records[owner].bases if owner in api.records else []:
        declared = api.functions.get(f"{base}::{method}", set())
        if any(b.virtual and b.accepts_calls_of(f) for b in declared):
            return True
        if inherits(api, f"{base}::{method}", f):
            return True
    return False


def all_bases(api: Api, name: str) -> set[str]:
    direct = api.records[name].bases if name in api.records else []
    return set(direct).union(*(all_bases(api, base) for base in direct))


def compare(old: Api, new: Api) -> tuple[list[str], list[str]]:
    """(breaking changes, additions), one line each."""
    breaks: list[str] = []
    added: list[str] = []

    for name, overloads in old.functions.items():
        now = new.functions.get(name, set())
        for f in overloads:
            if not any(n.accepts_calls_of(f) for n in now) and not inherits(new, name, f):
                breaks.append(f"{name}{f}: {'changed' if now else 'removed'}")
    for name, overloads in new.functions.items():
        before = old.functions.get(name, set())
        owner = name.rpartition("::")[0]
        for f in overloads - before:
            known = any(f.params == b.params and f.const == b.const for b in before)
            was_pure = any(b.pure for b in before if b.params == f.params)
            if f.pure and not was_pure and owner in old.records and not old.records[owner].final:
                breaks.append(f"{name}{f}: new pure virtual, user classes would become abstract")
            elif not known and f.access < 2 and not inherits(old, name, f):
                added.append(f"{name}{f}")
            was_open = any(b.virtual and not b.final for b in before if b.params == f.params)
            if f.final and owner in old.records and not old.records[owner].final:
                if was_open or inherits(old, name, f):
                    breaks.append(f"{name}{f}: became final, user classes cannot override it")

    for name, record in old.records.items():
        now = new.records.get(name)
        if now is None:
            breaks.append(f"{name}: removed")
            continue
        for base in record.bases:
            if base not in all_bases(new, name):
                breaks.append(f"{name}: no longer derives from {base}")
        if now.final and not record.final:
            breaks.append(f"{name}: became final")
        types = dict(now.fields)
        for f, t in record.fields:
            if f not in types:
                breaks.append(f"{name}::{f}: removed")
            elif types[f] != t:
                breaks.append(f"{name}::{f}: type changed from {t} to {types[f]}")
        if record.aggregate:
            names = [f for f, _ in record.fields if f in types]
            if not now.aggregate:
                breaks.append(f"{name}: no longer an aggregate, so {{...}} stops working")
            elif set(now.bases) - set(record.bases):
                breaks.append(f"{name}: new base, so {{...}} without field names stops working")
            elif [f for f, _ in now.fields][: len(names)] != names:
                breaks.append(f"{name}: fields reordered or inserted, new ones go last")
        before = dict(record.fields)
        added += [f"{name}::{f}" for f in types if f not in before]
    added += [name for name in new.records if name not in old.records]

    for name, text in old.others.items():
        if name not in new.others:
            breaks.append(f"{name}: removed")
        elif new.others[name] != text:
            breaks.append(f"{name}: changed from {text} to {new.others[name]}")
    added += [name for name in new.others if name not in old.others]
    return sorted(breaks), sorted(added)


def verdict(
    base: tuple[int, ...], version: tuple[int, ...], breaks: list[str], added: list[str]
) -> tuple[bool, str]:
    """(ok, message) for `version`, given the changes since release `base`."""
    major, minor, patch = base
    if breaks:
        needed, why = (major + 1, 0, 0), "breaking changes"
    elif added:
        needed, why = (major, minor + 1, 0), "additions"
    else:
        needed, why = (major, minor, patch + 1), "no API change"
    show = lambda v: ".".join(map(str, v))  # noqa: E731
    if version < base:
        return False, f"version {show(version)} is older than the release {show(base)}"
    if version == base:  # not bumped yet
        return not breaks, f"{why} since {show(base)}: the next version is at least {show(needed)}"
    ok = version >= needed
    return ok, f"{why} since {show(base)}: {show(version)} is {'fine' if ok else 'too small'}" + (
        "" if ok else f", it must be at least {show(needed)}"
    )


def git(*args: str) -> str:
    return subprocess.run(
        ["git", "-C", str(ROOT), *args], check=True, capture_output=True, text=True
    ).stdout.strip()


def project_version(tree: pathlib.Path) -> tuple[int, ...]:
    text = (tree / "CMakeLists.txt").read_text()
    return tuple(map(int, re.search(r"VERSION (\d+)\.(\d+)\.(\d+)\n", text).groups()))


def generate_version_header(tree: pathlib.Path, out: pathlib.Path) -> None:
    """What CMake makes of cmake/version.hpp.in, next to the other headers."""
    text = (tree / "cmake" / "version.hpp.in").read_text()
    version = project_version(tree)
    for key, value in zip(("MAJOR", "MINOR", "PATCH"), version):
        text = text.replace(f"@PROJECT_VERSION_{key}@", str(value))
    text = text.replace("@PROJECT_VERSION@", ".".join(map(str, version)))
    (out / "graphlib" / "version.hpp").write_text(text)


def rejected(sources: list[pathlib.Path], include: pathlib.Path) -> list[str]:
    """Those of `sources`, each with its errors, that do not compile on their own."""

    def errors(source: pathlib.Path) -> str | None:
        run = subprocess.run(
            [CLANG, "-std=c++20", "-fsyntax-only", "-xc++", "-Wno-pragma-once-outside-header"]
            + [f"-I{include}", str(source)],
            capture_output=True,
            text=True,
        )
        return f"{source}\n{run.stderr[:2000]}" if run.returncode else None

    with concurrent.futures.ThreadPoolExecutor(os.cpu_count()) as pool:
        return [f for f in pool.map(errors, sources) if f]


def without_accepted(lines: list[str], accepted: dict[str, str]) -> list[str]:
    for line in lines:
        if line in accepted:
            print(f"accepted: {line} ({accepted[line]})")
    return [line for line in lines if line not in accepted]


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("--base", help="release to compare with (default: the last v* tag)")
    base = parser.parse_args().base or git("describe", "--tags", "--abbrev=0", "--match", "v[0-9]*", "--exclude", "*-*")

    with tempfile.TemporaryDirectory() as tmp:
        old, new = pathlib.Path(tmp).resolve() / "old", pathlib.Path(tmp).resolve() / "new"
        old.mkdir()
        archive = subprocess.Popen(
            ["git", "-C", str(ROOT), "archive", base], stdout=subprocess.PIPE
        )
        with tarfile.open(fileobj=archive.stdout, mode="r|") as tar:
            tar.extractall(old, filter="data")
        if archive.wait():
            return 1
        shutil.copytree(ROOT / "include", new)
        generate_version_header(old, old / "include")
        generate_version_header(ROOT, new)

        resources = subprocess.run(
            [CLANG, "-print-resource-dir"], check=True, capture_output=True, text=True
        ).stdout.strip()
        flags = ["-resource-dir", resources]
        breaks, added = compare(read_api(old / "include", flags), read_api(new, flags))
        breaks, added = without_accepted(breaks, ACCEPTED), without_accepted(added, ACCEPTED)
        sources = [*sorted((old / "examples").glob("*.cpp")), old / "tests/package/main.cpp"]
        headers = sorted((new / "graphlib").rglob("*.hpp"))
        failed = rejected(sources + headers, new)
        print(f"compiled {len(sources)} sources of {base} and {len(headers)} headers on their own")
        breaks += [f"does not compile: {f}" for f in failed]

    for title, lines in (("Breaking", breaks), ("Added", added)):
        if lines:
            print(f"\n{title}:\n  " + "\n  ".join(lines))
    ok, message = verdict(project_version_of(base), project_version(ROOT), breaks, added)
    print(f"\n{'OK' if ok else 'FAILED'}: {message}")
    return 0 if ok else 1


def project_version_of(tag: str) -> tuple[int, ...]:
    return tuple(map(int, re.fullmatch(r"v(\d+)\.(\d+)\.(\d+)", tag).groups()))


if __name__ == "__main__":
    sys.exit(main())
