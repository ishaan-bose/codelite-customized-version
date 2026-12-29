#include "Python/clPython.hpp"
#include "RunDebug/SourceScan.hpp"

#include <doctest.h>

TEST_CASE("The libraries in a pyproject.toml")
{
    const auto entries = clPython::ParsePyproject(R"([project]
name = "app"
requires-python = ">=3.10"
dependencies = [
    "requests>=2.32",  # a comment
    "fastapi[standard] >= 0.1; python_version > '3.9'",
]

[project.optional-dependencies]
plot = ["matplotlib"]

[dependency-groups]
dev = ["pytest==8.0"]

[tool.ruff]
select = ["E"]
)");
    REQUIRE(entries.size() == 4);
    CHECK(entries[0].name == "requests");
    CHECK(entries[0].spec == ">=2.32");
    CHECK(entries[0].line == 4);
    CHECK(entries[1].name == "fastapi");
    CHECK(entries[1].spec == ">= 0.1");
    CHECK(entries[2].name == "matplotlib");
    CHECK(entries[3].name == "pytest");
}

TEST_CASE("A requirements.txt, and names of Python libraries")
{
    const auto entries = clPython::ParseRequirements("# x\nnumpy==2.0 # y\n-r other.txt\nhttps://a/b.whl\nFlask\n");
    REQUIRE(entries.size() == 2);
    CHECK(entries[0].name == "numpy");
    CHECK(entries[1].line == 4);
    CHECK(clPython::Normalise("Foo__Bar.baz") == "foo-bar-baz");
    CHECK_FALSE(clPython::IsValidName("--index-url"));
    CHECK(clPython::GetLibraryOfImport("cv2", "PIL pillow\ncv2 opencv-python\n") == "opencv-python");
    CHECK(clPython::GetLibraryOfImport("requests", "cv2 opencv-python\n") == "requests");
}

TEST_CASE("The tests of a Python file")
{
    const auto tests = SourceScan::FindPythonTests(R"(import unittest

def test_one():
    def test_inner():
        pass

def helper():
    """
def test_in_text():
"""

class TestThings:
    def setup_method(self):
        pass

    def test_two(self):
        pass

class Other(unittest.TestCase):
    def test_three(self):
        pass

class NotATest:
    def test_no(self):
        pass
)");
    REQUIRE(tests.size() == 3);
    CHECK(tests[0].name == "test_one");
    CHECK(tests[0].line == 2);
    CHECK(tests[1].name == "TestThings::test_two");
    CHECK(tests[2].name == "Other::test_three");
}
