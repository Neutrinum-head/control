import unittest
from pathlib import Path
from pre_code_audit import introduced, matches, path

class AuditTests(unittest.TestCase):
    def test_known_point(self):
        self.assertEqual(introduced("", "p.draw(o+Point{1,2});", "a")[0]["rule"], "R01_POINT_ADD")
    def test_known_padding(self):
        self.assertEqual(introduced("", 'char name[30]="SYNTH ";', "a")[0]["rule"], "R02_PADDED_CHAR")
    def test_replacement(self):
        self.assertEqual(introduced('char name[30]="SYNTH ";', "char name[30]; name[0]='S';", "a"), [])
    def test_unchanged(self):
        self.assertEqual(introduced("nav.push<View>();", "\nnav.push<View>();", "a"), [])
    def test_repeated(self):
        s="nav.push<View>();"
        self.assertEqual(len(introduced(s, s+"\n"+s, "a")), 1)
    def test_distinct_review(self):
        a=introduced("", "nav.push<View>();", "a")[0]["id"]
        b=introduced("", "nav.push<Other>();", "a")[0]["id"]
        self.assertNotEqual(a,b)
    def test_path(self):
        with self.assertRaises(ValueError):
            path("neptun_hackrf_sdk/../x")
    def test_archived_f1_f2_source(self):
        root=Path(__file__).resolve().parent.parent
        f1=(root/"p08a_f1/main.cpp").read_text()
        f2=(root/"p08a_f2/main.cpp").read_text()
        rules=lambda s,r: sum(x[0]==r for x in matches(s))
        self.assertEqual(rules(f1,"R01_POINT_ADD"),5)
        self.assertEqual(rules(f2,"R01_POINT_ADD"),0)
        self.assertEqual(rules(f1,"R02_PADDED_CHAR"),rules(f2,"R02_PADDED_CHAR")+1)

if __name__=="__main__":
    unittest.main()
