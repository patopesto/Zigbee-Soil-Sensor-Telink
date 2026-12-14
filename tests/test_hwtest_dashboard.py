"""Parse the hw-test lines even when the serial link corrupts separators."""
import importlib.util
from pathlib import Path
import unittest

spec = importlib.util.spec_from_file_location(
    'hwtest_dashboard', Path(__file__).resolve().parents[1] / 'tools/hwtest_dashboard.py')
dashboard = importlib.util.module_from_spec(spec)
spec.loader.exec_module(dashboard)

SAMPLE = '#47 btn=1 probe_adc=10155 ref_adc=10167 light_mv=3 vbat_mv=3426 T=2237 RH=4829'
SETTLE = ('#48 settle 1:905:1550 5:2723:3209 20:6807:7062 50:9574:9635 '
          '100:10117:10135 300:10172:10183')


class HwTestDashboardParseTest(unittest.TestCase):
    def test_sample(self):
        sample = dashboard.parse(SAMPLE)
        self.assertEqual(sample['n'], 47)
        self.assertEqual(sample['button'], 1)
        self.assertEqual(sample['probe_adc'], 10155)
        self.assertEqual(sample['ref_adc'], 10167)
        self.assertEqual(sample['light_mv'], 3)
        self.assertEqual(sample['vbat_mv'], 3426)
        self.assertEqual(sample['temp_c'], 22.37)
        self.assertEqual(sample['rh'], 48.29)

    def test_sample_with_corrupted_separators(self):
        line = SAMPLE.replace(' ', '\ufffd').replace('_', '\ufffd')
        sample = dashboard.parse(line)
        self.assertEqual(sample['probe_adc'], 10155)
        self.assertEqual(sample['vbat_mv'], 3426)
        self.assertEqual(sample['temp_c'], 22.37)
        self.assertEqual(sample['rh'], 48.29)

    def test_settle(self):
        sweep = dashboard.parse_sweep(SETTLE)
        self.assertEqual(sweep['n'], 48)
        self.assertEqual([p['ms'] for p in sweep['points']], [1, 5, 20, 50, 100, 300])

    def test_settle_with_corrupted_separators(self):
        line = SETTLE.replace(' ', '\ufffd')
        sweep = dashboard.parse_sweep(line)
        self.assertEqual(sweep['n'], 48)
        self.assertEqual([p['ms'] for p in sweep['points']], [1, 5, 20, 50, 100, 300])

    def test_rejects_other_lines(self):
        self.assertIsNone(dashboard.parse('#48 button held: PD3 and LED on'))
        self.assertIsNone(dashboard.parse('#47 btn=1 probe_adc=10155'))
        self.assertIsNone(dashboard.parse_sweep(SAMPLE))
        self.assertIsNone(dashboard.parse('ZS-304Z hw-test: LED=PD2 BTN=PB6 PWR=PD3'))


if __name__ == '__main__':
    unittest.main()
