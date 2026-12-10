#!/usr/bin/env python3
"""Offline verification of the 0.8.7 device preflight, not a launch authorization."""
import argparse
import json
import pathlib
import sys
import unittest

RESOURCES = ("Skyrim.esm", "Update.esm", "Skyrim - Meshes.bsa",
             "Skyrim - Textures.bsa", "Skyrim - Interface.bsa", "Skyrim - Sounds.bsa")
POSITIVE = ("image_mapped", "thread_prepared", "tls_template_verified",
            "nonsteam_iat_bound", "protected_iat_slots_preserved",
            "entry_symbol_present", "entry_stack_prepared",
            "runtime_import_tests_passed", "base_resource_headers_passed",
            "runtime_resource_routing_passed", "entry_preparation_passed")
NEGATIVE = ("authentication_verified", "original_entry_called",
            "original_game_executed", "game_build_ready", "iat_bound",
            "tls_callbacks_executed", "delay_import_present")
COUNTS = {"nonsteam_iat_bound_count": 261, "steam_import_count": 5,
          "steam_iat_slots_unmodified": 5, "runtime_import_tests": 2,
          "runtime_import_tests_successful": 2, "runtime_import_tests_failed": 0,
          "runtime_resource_count": 6, "runtime_resources_readable": 6,
          "missing_binding_registrations": 0, "missing_nonsteam_import_registrations": 0,
          "missing_tls_callbacks": 0, "tls_callbacks": 0}

def flag(report, key):
    value = report.get(key)
    if type(value) not in (int, bool) or value not in (0, 1):
        raise ValueError("Invalid flag: " + key)
    return bool(value)

def validate(report):
    if not isinstance(report, dict) or type(report.get("schema")) is not int or report["schema"] != 1 or report.get("version") != "0.8.7":
        raise ValueError("Expected 0.8.7 schema 1 device report")
    failures = [k for k in POSITIVE if not flag(report, k)]
    for key in NEGATIVE:
        if flag(report, key):
            raise ValueError("Unexpected state in preparation-only report: " + key)
    for key, expected in COUNTS.items():
        value = report.get(key)
        if type(value) is not int or value < 0:
            raise ValueError("Invalid count: " + key)
        if value != expected:
            failures.append(key)
    if report.get("missing_or_invalid_base_resources") != []:
        failures.append("missing_or_invalid_base_resources")
    if report.get("runtime_resource_states") != dict.fromkeys(RESOURCES, "ok"):
        failures.append("runtime_resource_states")
    return {"version": "0.8.8", "device_preflight_passed": not failures,
            "preflight_failures": failures, "report_attested": False,
            "authentication_verified": False, "original_entry_called": False,
            "launch_allowed": False,
            "remaining_blockers": ["supported_authentication_provider_for_exact_ios_build",
                "runtime_behavior_beyond_two_test_calls", "original_entry_execution_not_tested"],
            "resource_validation_scope": "six headers, not full archives",
            "runtime_validation_scope": "two read-only Win32 calls, not all 261 bindings"}

class Tests(unittest.TestCase):
    def setUp(self):
        self.report = dict(schema=1, version="0.8.7", **COUNTS)
        self.report.update(dict.fromkeys(POSITIVE, 1))
        self.report.update(dict.fromkeys(NEGATIVE, False))
        self.report.update(missing_or_invalid_base_resources=[],
                           runtime_resource_states=dict.fromkeys(RESOURCES, "ok"))
    def test_preflight_is_not_launch(self):
        out = validate(self.report)
        self.assertTrue(out["device_preflight_passed"])
        self.assertFalse(out["launch_allowed"])
    def test_bad_count(self):
        self.report["nonsteam_iat_bound_count"] = 260
        self.assertFalse(validate(self.report)["device_preflight_passed"])
    def test_missing_resource(self):
        self.report["runtime_resource_states"].pop("Skyrim.esm")
        self.assertFalse(validate(self.report)["device_preflight_passed"])
    def test_fabricated_authentication(self):
        self.report["authentication_verified"] = True
        with self.assertRaises(ValueError):
            validate(self.report)
    def test_invalid_flag(self):
        self.report["entry_preparation_passed"] = 1.0
        with self.assertRaises(ValueError):
            validate(self.report)
    def test_missing_flag(self):
        self.report.pop("original_entry_called")
        with self.assertRaises(ValueError):
            validate(self.report)

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("report", type=pathlib.Path, nargs="?")
    parser.add_argument("--self-test", action="store_true")
    args = parser.parse_args()
    if args.self_test:
        return 0 if unittest.TextTestRunner(verbosity=2).run(
            unittest.defaultTestLoader.loadTestsFromTestCase(Tests)).wasSuccessful() else 1
    if not args.report:
        parser.error("Specify EntryResourceDiagnostics.json")
    try:
        with args.report.open("rb") as stream:
            raw = stream.read(65537)
        if len(raw) > 65536:
            raise ValueError("Report too large")
        result = validate(json.loads(raw))
        print(json.dumps(result, indent=2))
        return 0 if result["device_preflight_passed"] else 1
    except (OSError, ValueError) as exc:
        print("Invalid report: " + str(exc), file=sys.stderr)
        return 2

if __name__ == "__main__":
    sys.exit(main())
