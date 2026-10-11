"""Held-out portable boundary and compile-graph fixtures (no compiler/model required)."""

from pathlib import Path
import tempfile
import unittest

from core_gate import check_boundary, validate_compile_sources, validate_registration


class CoreGateTests(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory()
        self.addCleanup(self.temporary.cleanup)
        self.root = Path(self.temporary.name)
        self.core = self.root / "src/core"
        self.core.mkdir(parents=True)
        (self.core / "CMakeLists.txt").write_text("add_library(core INTERFACE)")
        tests = self.root / "tests/core"
        tests.mkdir(parents=True)
        (tests / "CMakeLists.txt").write_text("fixture")
        self.source = self.core / "note.hpp"
        self.source.write_text("#include <cstdint>\nclass Note {};\n")
        self.build = self.root / "build-core"

    def test_play_profile_requires_demo_as_well_as_tests(self):
        validate_registration({"tests": [{"name": "CoreTests"}]})
        validate_registration({"tests": [{"name": "CoreTests"}, {"name": "CoreEditPlay"}]}, demo=True)
        with self.assertRaises(ValueError):
            validate_registration({"tests": [{"name": "CoreTests"}]}, demo=True)

    def test_publication_profile_requires_both_actual_demos(self):
        names = ["CoreTests", "CoreEditPlay", "CoreLiveEditPlay"]
        validate_registration({"tests": [{"name": name} for name in names]}, demo=True, extra_tests=("CoreLiveEditPlay",))
        for missing in names:
            with self.subTest(missing=missing), self.assertRaises(ValueError):
                validate_registration({"tests": [{"name": name} for name in names if name != missing]},
                                      demo=True, extra_tests=("CoreLiveEditPlay",))

    def test_bounded_profile_requires_every_demo_and_tests(self):
        names = ["CoreTests", "CoreEditPlay", "CoreLiveEditPlay", "CoreBoundedPlay"]
        extras = ("CoreLiveEditPlay", "CoreBoundedPlay")
        validate_registration({"tests": [{"name": n} for n in names]}, demo=True, extra_tests=extras)
        for missing in names:
            with self.subTest(missing=missing), self.assertRaises(ValueError):
                validate_registration({"tests": [{"name": n} for n in names if n != missing]},
                                      demo=True, extra_tests=extras)

    def test_handoff_profile_requires_all_four_demos_and_tests(self):
        names = ["CoreTests", "CoreEditPlay", "CoreLiveEditPlay", "CoreBoundedPlay", "CoreHandoffPlay"]
        extras = ("CoreLiveEditPlay", "CoreBoundedPlay", "CoreHandoffPlay")
        validate_registration({"tests": [{"name": n} for n in names]}, demo=True, extra_tests=extras)
        for missing in names:
            with self.subTest(missing=missing), self.assertRaises(ValueError):
                validate_registration({"tests": [{"name": n} for n in names if n != missing]},
                                      demo=True, extra_tests=extras)

    def test_fault_profile_requires_all_six_real_registrations(self):
        from allocation_gate import TARGETS
        validate_registration({"tests": [{"name": n} for n in TARGETS]}, demo=True, extra_tests=TARGETS)
        for missing in TARGETS:
            with self.subTest(missing=missing), self.assertRaises(ValueError):
                validate_registration({"tests": [{"name": n} for n in TARGETS if n != missing]},
                                      demo=True, extra_tests=TARGETS)

    def test_reposition_profile_requires_all_seven_registrations(self):
        from allocation_gate import TARGETS
        names = (*TARGETS, "CoreRepositionPlay")
        validate_registration({"tests": [{"name": n} for n in names]}, demo=True, extra_tests=names)
        for missing in names:
            with self.subTest(missing=missing), self.assertRaises(ValueError):
                validate_registration({"tests": [{"name": n} for n in names if n != missing]},
                                      demo=True, extra_tests=names)

    def test_resumption_profile_requires_all_eight_registrations(self):
        from allocation_gate import TARGETS
        names = (*TARGETS, "CoreRepositionPlay", "CoreResumePlay")
        validate_registration({"tests": [{"name": n} for n in names]}, demo=True, extra_tests=names)
        for missing in names:
            with self.subTest(missing=missing), self.assertRaises(ValueError):
                validate_registration({"tests": [{"name": n} for n in names if n != missing]},
                                      demo=True, extra_tests=names)

    def test_codec_profile_requires_all_nine_registrations(self):
        from allocation_gate import TARGETS
        names = (*TARGETS, "CoreRepositionPlay", "CoreResumePlay", "CoreCodecPlay")
        validate_registration({"tests": [{"name": n} for n in names]}, demo=True, extra_tests=names)
        for missing in names:
            with self.subTest(missing=missing), self.assertRaises(ValueError):
                validate_registration({"tests": [{"name": n} for n in names if n != missing]},
                                      demo=True, extra_tests=names)

    def test_sample_and_synthesis_profiles_require_every_target(self):
        from allocation_gate import TARGETS
        prior = (*TARGETS, 'CoreRepositionPlay', 'CoreResumePlay', 'CoreCodecPlay')
        for extra in (('CoreSampleClockPlay',), ('CoreSampleClockPlay','CoreRenderPlay')):
            names = (*prior,*extra)
            validate_registration({'tests': [{'name': n} for n in names]}, demo=True, extra_tests=names)
            for missing in names:
                with self.subTest(extra=extra,missing=missing), self.assertRaises(ValueError):
                    validate_registration({'tests': [{'name': n} for n in names if n != missing]},
                                          demo=True, extra_tests=names)

    def test_malformed_empty_or_duplicate_registration_rejected(self):
        for tests in (None, [], [{"name": 1}], [{"name": "CoreTests"}] * 2):
            with self.subTest(tests=tests), self.assertRaises(ValueError):
                validate_registration({"tests": tests})

    def test_standard_and_internal_includes_pass(self):
        (self.core / "types.hpp").write_text("#include <optional>\n")
        self.source.write_text('#include "types.hpp"\n#include <variant>\n// ModelStack is excluded\n')
        check_boundary(self.root)

    def test_numeric_math_allowed_without_platform_discovery(self):
        self.source.write_text('#include <cmath>\ndouble sine(double x) { return std::sin(x); }\n')
        check_boundary(self.root)

    def test_platform_global_and_ambient_discovery_rejected(self):
        for text in ('#include <filesystem>', '#include <chrono>', '#include <random>',
                     '#include "deluge/model/model_stack.h"', 'auto x = currentSong;', 'ModelStack* context;',
                     '#include SOME_HEADER'):
            self.source.write_text(text)
            with self.subTest(text=text), self.assertRaises(ValueError):
                check_boundary(self.root)

    def test_existing_external_relative_header_still_rejected(self):
        legacy = self.root / "src/deluge"
        legacy.mkdir()
        (legacy / "note.h").write_text("legacy")
        self.source.write_text('#include "../deluge/note.h"')
        with self.assertRaisesRegex(ValueError, "non-core"):
            check_boundary(self.root)

    def test_missing_cpp_model_rejected(self):
        self.source.unlink()
        with self.assertRaisesRegex(ValueError, "no C\\+\\+"):
            check_boundary(self.root)

    def entry(self, path, flags="-m64"):
        return {"file": str(path), "directory": str(self.root), "command": f"g++ {flags} -c fixture.cpp"}

    def test_compile_graph_permits_only_core_tests_and_framework(self):
        entries = [self.entry(self.source), self.entry(self.root / "tests/core/note_tests.cpp"),
                   self.entry(self.build / "_deps/cpputest-src/src/CppUTest/TestHarness.cpp")]
        validate_compile_sources(self.root, self.build, entries, 64)

    def test_legacy_compiled_source_and_prefix_collision_rejected(self):
        for path in (self.root / "src/deluge/model/note.cpp", self.root / "src/core-other/note.cpp"):
            with self.subTest(path=path), self.assertRaisesRegex(ValueError, "unexpected compiled"):
                validate_compile_sources(self.root, self.build, [self.entry(path)], 64)

    def test_empty_or_framework_only_graph_rejected(self):
        for entries in ([], [self.entry(self.build / "_deps/cpputest-src/framework.cpp")]):
            with self.subTest(entries=entries), self.assertRaises(ValueError):
                validate_compile_sources(self.root, self.build, entries, 64)

    def test_pointer_architecture_flag_required(self):
        with self.assertRaisesRegex(ValueError, "architecture flag"):
            validate_compile_sources(self.root, self.build, [self.entry(self.source, "-m32")], 64)


if __name__ == "__main__":
    unittest.main()
