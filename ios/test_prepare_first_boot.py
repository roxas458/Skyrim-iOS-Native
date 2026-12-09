import unittest
from prepare_first_boot import next_steps
class BootReadinessTests(unittest.TestCase):
    def test_empty(self):
        self.assertIn("private_apple_sdk_environment_required",next_steps({}))
        self.assertIn("original_ios_link_required",next_steps({}))
    def test_static_build_never_enables_boot(self):
        r=dict(static_checks_passed=True,apple_sdk_available=True,original_ios_compile_passed=True,original_ios_link_passed=True)
        b=next_steps(r)
        self.assertNotIn("original_ios_link_required",b)
        self.assertIn("supported_authentication_not_established",b)
        self.assertIn("device_execution_not_verified",b)
if __name__=="__main__":
    unittest.main()
