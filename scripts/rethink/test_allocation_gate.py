"""Held-out trusted allocation/sanitizer evidence validation regressions."""
import json
import unittest

from allocation_gate import OPERATIONS, SAN_FLAGS, validate_fault_reports, validate_probe, validate_sanitizer_flags


class AllocationGateTests(unittest.TestCase):
    def reports(self, omit=None, **patch):
        return '\n'.join('ALLOCATION_SWEEP ' + json.dumps({"operation": name, "allocations": 3, "failures": 3,
                          "unchanged": True, "balanced": True, "sentinel": True, **patch})
                         for name in sorted(OPERATIONS - {omit}))

    def test_complete_actual_evidence_schema(self):
        self.assertEqual(len(validate_fault_reports(self.reports())), 18)

    def test_every_operation_is_mandatory(self):
        for name in OPERATIONS:
            with self.subTest(name=name), self.assertRaises(ValueError):
                validate_fault_reports(self.reports(omit=name))

    def test_counts_must_be_real_positive_and_all_points_executed(self):
        for patch in ({"allocations": 0}, {"allocations": True}, {"allocations": -1},
                      {"failures": 2}, {"failures": True}, {"unchanged": False},
                      {"balanced": "true"}, {"sentinel": None}):
            with self.subTest(patch=patch), self.assertRaises(ValueError):
                validate_fault_reports(self.reports(**patch))

    def test_extra_operation_is_required_without_weakening_old_matrix(self):
        with self.assertRaises(ValueError):
            validate_fault_reports(self.reports(), extra_operations=("reposition",))
        extra = 'ALLOCATION_SWEEP ' + json.dumps({"operation": "reposition", "allocations": 2, "failures": 2,
                                                 "unchanged": True, "balanced": True, "sentinel": True})
        self.assertEqual(len(validate_fault_reports(self.reports() + '\n' + extra, ("reposition",))), 19)
        for omitted in OPERATIONS:
            with self.subTest(omitted=omitted), self.assertRaises(ValueError):
                validate_fault_reports(self.reports(omit=omitted) + '\n' + extra, ("reposition",))

    def test_resumption_profile_requires_both_extra_operations(self):
        def extra(name):
            return 'ALLOCATION_SWEEP ' + json.dumps({"operation": name, "allocations": 2, "failures": 2,
                                                    "unchanged": True, "balanced": True, "sentinel": True})
        validate_fault_reports(self.reports() + '\n' + extra('reposition') + '\n' + extra('resume'), ('reposition', 'resume'))
        for missing in ('reposition', 'resume'):
            with self.subTest(missing=missing), self.assertRaises(ValueError):
                validate_fault_reports(self.reports() + '\n' + extra('resume' if missing == 'reposition' else 'reposition'),
                                       ('reposition', 'resume'))

    def test_codec_profile_requires_all_old_and_new_operations(self):
        names = ('reposition', 'resume', 'encode-clip', 'decode-clip')
        def extra(name):
            return 'ALLOCATION_SWEEP ' + json.dumps({"operation": name, "allocations": 2, "failures": 2,
                                                    "unchanged": True, "balanced": True, "sentinel": True})
        text = self.reports() + '\n' + '\n'.join(map(extra,names))
        self.assertEqual(len(validate_fault_reports(text, names)),22)
        for missing in names:
            with self.subTest(missing=missing), self.assertRaises(ValueError):
                validate_fault_reports(self.reports() + '\n' + '\n'.join(extra(n) for n in names if n != missing), names)

    def test_sample_and_synthesis_matrices_require_all_old_and_new_cases(self):
        prior = ('reposition','resume','encode-clip','decode-clip')
        def extra(name):
            return 'ALLOCATION_SWEEP ' + json.dumps({'operation': name,'allocations': 2,'failures': 2,
                                                    'unchanged': True,'balanced': True,'sentinel': True})
        for suffix in (('map-events',),('map-events','render-block')):
            names=(*prior,*suffix)
            self.assertEqual(len(validate_fault_reports(self.reports()+'\n'+'\n'.join(map(extra,names)), names)),18+len(names))
            for missing in names:
                with self.subTest(suffix=suffix,missing=missing), self.assertRaises(ValueError):
                    validate_fault_reports(self.reports()+'\n'+'\n'.join(extra(n) for n in names if n!=missing),names)

    def test_duplicate_report_rejected(self):
        text = self.reports()
        with self.assertRaises(ValueError):
            validate_fault_reports(text + '\n' + text.splitlines()[0])

    def test_instrumentation_required_on_every_compilation(self):
        good = {"arguments": ["g++-14", *SAN_FLAGS, "-c", "core.cpp"]}
        validate_sanitizer_flags([good])
        for flag in SAN_FLAGS:
            with self.subTest(flag=flag), self.assertRaises(ValueError):
                validate_sanitizer_flags([good, {"command": 'g++-14 ' + ' '.join(set(SAN_FLAGS) - {flag})}])
        with self.assertRaises(ValueError):
            validate_sanitizer_flags([{"command": 'g++-14 ' + ' '.join(SAN_FLAGS) + ' -fno-sanitize=all'}])

    def test_tool_controls_require_specific_diagnostics_and_status(self):
        validate_probe('control', 0, 'sanitizer-control-7')
        for mode, marker in (("uaf", "AddressSanitizer: heap-use-after-free"),
                             ("ub", "runtime error: signed integer overflow"),
                             ("leak", "LeakSanitizer: detected memory leaks")):
            validate_probe(mode, 1, marker)
            with self.subTest(mode=mode), self.assertRaises(ValueError):
                validate_probe(mode, 0, marker)
            with self.subTest(mode=mode), self.assertRaises(ValueError):
                validate_probe(mode, 126, 'Permission denied')
        with self.assertRaises(ValueError):
            validate_probe('control', 1, 'sanitizer-control-7')


if __name__ == '__main__':
    unittest.main()
