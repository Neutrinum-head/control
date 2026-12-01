import copy
import json
import unittest
from validate_profile import parse, UINT64_MAX

BASE = {'name': 'Профіль', 'bands': [{'name': 'Інтервал', 'start_hz': 1, 'stop_hz': 2}]}


def encoded(obj):
    return json.dumps(obj, ensure_ascii=True).encode('utf-8')


class ProfileContract(unittest.TestCase):
    def test_valid(self):
        for lo, hi in [(0, 1), (1, 2), (UINT64_MAX - 1, UINT64_MAX)]:
            with self.subTest(lo=lo, hi=hi):
                obj = copy.deepcopy(BASE)
                obj['bands'][0].update(start_hz=lo, stop_hz=hi)
                self.assertEqual(parse(encoded(obj)), obj)

    def test_order_preserved(self):
        obj = copy.deepcopy(BASE)
        obj['bands'].append({'name': 'Second', 'start_hz': 2, 'stop_hz': 3})
        self.assertEqual(parse(encoded(obj)), obj)

    def test_invalid_types_and_bounds(self):
        for key in ('start_hz', 'stop_hz'):
            for value in (True, False, None, '1', 1.0, -1, UINT64_MAX + 1, [], {}):
                with self.subTest(key=key, value=value):
                    obj = copy.deepcopy(BASE)
                    obj['bands'][0][key] = value
                    with self.assertRaises(ValueError):
                        parse(encoded(obj))

    def test_bad_intervals(self):
        for lo, hi in [(1, 1), (2, 1), (UINT64_MAX, UINT64_MAX)]:
            obj = copy.deepcopy(BASE)
            obj['bands'][0].update(start_hz=lo, stop_hz=hi)
            with self.assertRaises(ValueError):
                parse(encoded(obj))

    def test_names(self):
        for value in ('', '  ', None, 1, '\nname', '\ud800'):
            for target in ('profile', 'band'):
                obj = copy.deepcopy(BASE)
                (obj if target == 'profile' else obj['bands'][0])['name'] = value
                with self.subTest(value=value, target=target), self.assertRaises(ValueError):
                    parse(encoded(obj))

    def test_structure(self):
        for obj in (None, [], {}, {'name': 'x', 'bands': []}, {'name': 'x', 'bands': [1]},
                    {'name': 'x', 'bands': [{'name': 'x'}]}, {**BASE, 'extra': 0}):
            with self.subTest(obj=obj), self.assertRaises(ValueError):
                parse(encoded(obj))

    def test_invalid_encoding_and_json(self):
        for raw in (b'\xff', b'{', b'{"name":"x","name":"y","bands":[]}',
                    b'{"name":"x","bands":[{"name":"a","start_hz":NaN,"stop_hz":2}]}',
                    b'{"name":"x","bands":[{"name":"a","start_hz":1,"start_hz":0,"stop_hz":2}]}'):
            with self.subTest(raw=raw), self.assertRaises(ValueError):
                parse(raw)


if __name__ == '__main__':
    unittest.main()
