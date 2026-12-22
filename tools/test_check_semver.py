#!/usr/bin/env python3
"""Tests of check_semver.py on small headers: python3 -m unittest tools/test_check_semver.py"""

import pathlib
import sys
import tempfile
import unittest

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
import check_semver as cs  # noqa: E402

BASE = """
#define GRAPHLIB_FLAG 1
namespace graphlib {
enum class Side { left, right = 5 };
using Real = double;
struct Opts { double width = 1.0; int count = 2; };
class Shape {
public:
    explicit Shape(int n);
    virtual ~Shape() = default;
    virtual void draw(int x);
    virtual int area() const = 0;
    void move(double dx, double dy = 0.0);
    int id() const;
    static Shape* make();
    int tag;
protected:
    void touch();
private:
    int secret_;
};
class Box : public Shape {
public:
    Box();
    int area() const override;
};
int plot(const double* x);
constexpr int limit() { return 3; }
constexpr int kMax = 4;
class Plain { int hidden_; };
class Value {
public:
    friend bool operator==(const Value&, const Value&) = default;
    friend class Box;
};
struct Error { explicit Error(const char*); };
class ValueError : public Error { using Error::Error; };
template <class T> T twice(T v) { return v + v; }
namespace detail { void helper(int); }
}
"""


def api(files: str | dict[str, str]) -> cs.Api:
    with tempfile.TemporaryDirectory() as tmp:
        include = pathlib.Path(tmp).resolve()
        (include / "graphlib").mkdir()
        for name, text in (files if isinstance(files, dict) else {"a.hpp": files}).items():
            (include / "graphlib" / name).write_text("#pragma once\n" + text)
        return cs.read_api(include, [])


class Compare(unittest.TestCase):
    def changes(self, *edits: tuple[str, str]) -> tuple[list[str], list[str]]:
        source = BASE
        for old, new in edits:
            self.assertEqual(source.count(old), 1, old)
            source = source.replace(old, new)
        return cs.compare(api(BASE), api(source))

    def test_breaking(self):
        for old, new in [
            ("int plot(const double* x);", ""),
            ("int plot(const double* x);", "int plot(const float* x);"),
            ("int plot(const double* x);", "int plot(const double* x, int n);"),
            ("int plot(const double* x);", "void plot(const double* x);"),
            ("int plot(const double* x);", "int plot(const double* x) = delete;"),
            ("double dy = 0.0", "double dy"),
            ("int id() const;", "int id();"),
            ("static Shape* make();", "Shape* make();"),
            ("virtual void draw(int x);", "void draw(int x);"),
            ("virtual void draw(int x);", "virtual void draw(int x, int y = 0);"),
            ("virtual void draw(int x);", "virtual void draw(int x) = 0;"),
            ("int id() const;", "int id() const; virtual void more() = 0;"),
            ("    void touch();", "private: void touch();"),
            ("int tag;", "long tag;"),
            ("int tag;", ""),
            ("double width = 1.0; int count = 2;", "int count = 2; double width = 1.0;"),
            ("double width = 1.0;", "double height = 1.0; double width = 1.0;"),
            ("struct Opts {", "struct Opts { Opts(int);"),
            ("left, right = 5", "left"),
            ("left, right = 5", "left, middle = 5, right"),
            ("using Real = double;", "using Real = float;"),
            ("class Box : public Shape", "class Box final : public Shape"),
            ("class Box : public Shape", "class Box"),
            ("#define GRAPHLIB_FLAG 1", ""),
            ("constexpr int limit()", "inline int limit()"),
            ("constexpr int kMax", "inline const int kMax"),
            ("class Plain {", "class Plain { public: Plain(int); private:"),
            ("class Plain {", "class Plain { Plain() = default;"),
            ("friend bool operator==(const Value&, const Value&) = default;", ""),
            ("{ using Error::Error; }", "{}"),
            ("virtual void draw(int x);", "virtual void draw(int x) final;"),
            ("    Box();", "    Box(); void draw(int x) final;"),
            ("    int secret_;", "    int secret_; virtual void more() = 0;"),
            ("    virtual void draw(int x);", "private: virtual void draw(int x); public:"),
            ("struct Opts {", "struct Extra {}; struct Opts : Extra {"),
            ("template <class T> T twice(T v)", "template <class T, class U> T twice(T v)"),
        ]:
            with self.subTest(old=old, new=new):
                source_edits = [(old, new)]
                if new == "class Box":
                    source_edits.append(("int area() const override;", "int area() const;"))
                self.assertTrue(self.changes(*source_edits)[0])

    def test_additions(self):
        for old, new in [
            ("int plot(const double* x);", "int plot(const double* x); int plot(int);"),
            ("int plot(const double* x);", "int plot(const double* x); int bar();"),
            ("int id() const;", "int id() const; virtual void more();"),
            ("int count = 2;", "int count = 2; int extra = 0;"),
            ("left, right = 5", "left, right = 5, top"),
            ("using Real = double;", "using Real = double; using Whole = int;"),
        ]:
            with self.subTest(new=new):
                breaks, added = self.changes((old, new))
                self.assertEqual(breaks, [])
                self.assertTrue(added)

    def test_no_change(self):
        for old, new in [
            ("int secret_;", "double renamed_; void hidden();"),
            ("void helper(int);", ""),
            ("return v + v;", "return 2 * v;"),
            ("int plot(const double* x);", "[[nodiscard]] int plot(double const* values);"),
            ("double width = 1.0;", "double width = 3.0;"),
            ("Box();", "Box(); void draw(int x) override;"),  # overrides are no new API
            ("void move(double dx,", "void move(const double dx,"),
            ("int plot(const double* x);", "int plot(const double* const x);"),
            ("template <class T> T twice", "template <class T> /* twice */ T twice"),
            ("class Plain {", "class Plain { public: Plain(); private:"),
            ("    friend class Box;", ""),
            ("    int secret_;", "    int secret_; virtual void hook();"),
            ("    int area() const override;", ""),
        ]:
            with self.subTest(new=new):
                self.assertEqual(self.changes((old, new)), ([], []))

    def test_a_new_default_parameter_keeps_old_calls(self):
        self.assertEqual(self.changes(("double dy = 0.0", "double dy = 0.0, int n = 1"))[0], [])

    def test_a_base_may_move_up(self):
        breaks, _ = self.changes(
            ("class Box : public Shape", "class Middle : public Shape {};\nclass Box : public Middle")
        )
        self.assertEqual(breaks, [])

    def test_the_umbrella_keeps_its_headers(self):
        files = {"a.hpp": BASE, "graphlib.hpp": '#include "graphlib/a.hpp"\n'}
        breaks, _ = cs.compare(api(files), api({**files, "graphlib.hpp": ""}))
        self.assertEqual(breaks, ["<graphlib/graphlib.hpp> includes graphlib/a.hpp: removed"])

    def test_headers_compile_alone(self):
        with tempfile.TemporaryDirectory() as tmp:
            headers = pathlib.Path(tmp) / "graphlib"
            headers.mkdir()
            (headers / "good.hpp").write_text("#pragma once\nstruct Good {};\n")
            (headers / "bad.hpp").write_text("#pragma once\ninline Good make();\n")
            failed = cs.rejected([headers / "good.hpp", headers / "bad.hpp"], pathlib.Path(tmp))
        self.assertEqual([f.split("\n")[0].rpartition("/")[2] for f in failed], ["bad.hpp"])

    def test_a_removed_header_breaks(self):
        self.assertIn("header <graphlib/a.hpp>: removed", cs.compare(api(BASE), api({"b.hpp": BASE}))[0])


class Accepted(unittest.TestCase):
    def test_both_halves_of_a_change_can_be_accepted(self):
        lines = ["f(int) -> void: changed", "g: removed"]
        self.assertEqual(cs.without_accepted(lines, {lines[0]: "why"}), ["g: removed"])
        self.assertEqual(cs.without_accepted(["f(long) -> void"], {"f(long) -> void": "why"}), [])


class Verdict(unittest.TestCase):
    def check(self, version, breaks=(), added=()):
        return cs.verdict((1, 1, 0), version, list(breaks), list(added))[0]

    def test_unbumped(self):
        self.assertTrue(self.check((1, 1, 0)))
        self.assertTrue(self.check((1, 1, 0), added=["f"]))
        self.assertFalse(self.check((1, 1, 0), breaks=["f"]))

    def test_bumped(self):
        self.assertTrue(self.check((1, 1, 1)))
        self.assertFalse(self.check((1, 1, 1), added=["f"]))
        self.assertTrue(self.check((1, 2, 0), added=["f"]))
        self.assertFalse(self.check((1, 2, 0), breaks=["f"]))
        self.assertTrue(self.check((2, 0, 0), breaks=["f"]))
        self.assertFalse(self.check((1, 0, 9)))


if __name__ == "__main__":
    unittest.main()
