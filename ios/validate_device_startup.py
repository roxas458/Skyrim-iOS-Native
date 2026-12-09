#!/usr/bin/env python3
"""Validate a local 0.8.3 physical-device report without game data or credentials.

A passing report is evidence of preparation only, not attested device execution,
ownership, successful guest entry, or gameplay. Never upload anything.
"""
import argparse
import json
import pathlib
import sys
import unittest

def validate(r):
    if not isinstance(r,dict) or type(r.get("schema")) is not int or r["schema"]!=1 or r.get("version")!="0.8.3":
        raise ValueError("Expected StartupDiagnostics.json from Startup Probe 0.8.3")
    booleans=("image_mapped","thread_prepared","tls_template_verified",
              "tls_callbacks_executed","original_game_executed",
              "authentication_verified","game_build_ready")
    for k in booleans:
        if type(r.get(k)) is not bool:
            raise ValueError("Missing or invalid boolean: "+k)
    # NSNumber may serialize the native integer macro as 0/1 instead of a JSON boolean.
    delay=r.get("delay_import_present")
    if type(delay) not in (bool,int) or delay not in (0,1):
        raise ValueError("Invalid delay_import_present flag")
    if any(r[k] for k in ("tls_callbacks_executed","original_game_executed","authentication_verified","game_build_ready")):
        raise ValueError("Unexpected execution/authentication claim in diagnostic build")
    if r["thread_prepared"] and not r["image_mapped"]:
        raise ValueError("Thread preparation without image")
    if r["tls_template_verified"] and not r["thread_prepared"]:
        raise ValueError("TLS verification without prepared thread")
    if type(r.get("steam_import_count")) is not int or r["steam_import_count"]<0:
        raise ValueError("Invalid authentication import count")
    checks={k:r[k] for k in ("image_mapped","thread_prepared","tls_template_verified")}
    blockers=[k for k,v in checks.items() if not v]
    if r["image_mapped"]:
        for k in ("tls_callbacks","missing_tls_callbacks","missing_nonsteam_import_registrations","steam_iat_slots_unmodified"):
            if type(r.get(k)) is not int or r[k]<0:
                raise ValueError("Missing or invalid counter: "+k)
        if r["missing_tls_callbacks"]>r["tls_callbacks"] or r.get("iat_bound") is not False:
            raise ValueError("Inconsistent callback inventory or IAT state")
        for k in ("missing_tls_callbacks","missing_nonsteam_import_registrations"):
            checks[k+"_zero"]=r[k]==0
            if r[k]: blockers.append(k)
    if r["delay_import_present"]: blockers.append("delay_import_support_unverified")
    return {"version":"0.8.4","checks":checks,"preparation_checks_passed":not blockers,
            "preparation_blockers":blockers,
            "remaining_game_blockers":["supported_authentication_for_selected_build","import_binding_and_runtime_behavior","original_entry_execution"],
            "device_report_is_self_reported":True,"device_identity_attested":False,
            "original_game_executed":False,"game_build_ready":False}

class Tests(unittest.TestCase):
    def setUp(self):
        self.r=dict(schema=1,version="0.8.3",image_mapped=True,thread_prepared=True,
                    tls_template_verified=True,tls_callbacks_executed=False,original_game_executed=False,
                    authentication_verified=False,game_build_ready=False,delay_import_present=False,
                    steam_import_count=5,tls_callbacks=0,missing_tls_callbacks=0,
                    missing_nonsteam_import_registrations=0,steam_iat_slots_unmodified=5,iat_bound=False)
    def test_good(self):
        out=validate(self.r)
        self.assertTrue(out["preparation_checks_passed"])
        self.assertFalse(out["game_build_ready"])
    def test_missing_import(self):
        self.r["missing_nonsteam_import_registrations"]=1
        self.assertFalse(validate(self.r)["preparation_checks_passed"])
    def test_early_failure(self):
        self.r.update(image_mapped=False,thread_prepared=False,tls_template_verified=False)
        for k in ("tls_callbacks","missing_tls_callbacks","missing_nonsteam_import_registrations","steam_iat_slots_unmodified","iat_bound"):
            self.r.pop(k)
        self.assertFalse(validate(self.r)["preparation_checks_passed"])
    def test_fake_success(self):
        self.r["authentication_verified"]=True
        with self.assertRaises(ValueError):validate(self.r)
    def test_native_integer_delay_flag(self):
        self.r["delay_import_present"]=0
        self.assertTrue(validate(self.r)["preparation_checks_passed"])
        self.r["delay_import_present"]=1
        self.assertFalse(validate(self.r)["preparation_checks_passed"])
        for invalid in (2,-1,"0",None,0.0):
            self.r["delay_import_present"]=invalid
            with self.assertRaises(ValueError):validate(self.r)
    def test_invalid_type(self):
        self.r["image_mapped"]=1
        with self.assertRaises(ValueError):validate(self.r)

def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("report",nargs="?",type=pathlib.Path)
    p.add_argument("--self-test",action="store_true")
    a=p.parse_args()
    if a.self_test:
        result=unittest.TextTestRunner(verbosity=2).run(unittest.defaultTestLoader.loadTestsFromTestCase(Tests))
        return 0 if result.wasSuccessful() else 1
    if not a.report:p.error("Specify StartupDiagnostics.json")
    try:
        with a.report.open("rb") as f:raw=f.read(65537)
        if len(raw)>65536:raise ValueError("Report too large")
        report=validate(json.loads(raw))
        print(json.dumps(report,indent=2))
        return 0 if report["preparation_checks_passed"] else 1
    except (OSError,ValueError) as e:
        print("Invalid report: "+str(e),file=sys.stderr)
        return 2
if __name__=="__main__":sys.exit(main())
