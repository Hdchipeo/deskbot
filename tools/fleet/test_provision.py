import sqlite3
import unittest
from pathlib import Path
from provision import statement


class CredentialTests(unittest.TestCase):
    def setUp(self):
        self.db = sqlite3.connect(':memory:')
        migrations = Path(__file__).resolve().parents[2]/'cloud/deskbot-cloud/migrations'
        for sql in sorted(migrations.glob('*.sql')):
            self.db.executescript(sql.read_text())
        self.record = dict(device_id='fixture-a', hardware_id='000000000001',
                           version=1, secret='a'*43)
        self.db.execute(statement('reserve', self.record))

    def test_duplicates_and_length(self):
        for key in ('device_id','hardware_id','secret'):
            other = dict(device_id='fixture-b', hardware_id='000000000002', version=1, secret='b'*43)
            other[key] = self.record[key]
            with self.assertRaises(sqlite3.IntegrityError):
                self.db.execute(statement('reserve', other))
        for invalid in ('Aaa','a_b','ab','a'*24,'-bot'):
            with self.assertRaises(ValueError):
                statement('reserve',dict(self.record,device_id=invalid))

    def test_version_and_revocation(self):
        v2 = dict(self.record,version=2,secret='b'*43)
        for action, record, count in [
                ('rotate',v2,0), ('activate',self.record,1), ('rotate',v2,1),
                ('rotate',v2,0), ('revoke',self.record,0), ('revoke',v2,1),
                ('activate',v2,0), ('rotate',dict(v2,version=3,secret='c'*43),0)]:
            sql = statement(action,record)
            self.assertNotIn(record['secret'], sql)
            self.assertEqual(self.db.execute(sql).rowcount,count)
        with self.assertRaises(sqlite3.IntegrityError):
            self.db.execute('DELETE FROM device_credentials')

    def tearDown(self):
        self.db.close()


if __name__ == '__main__':
    unittest.main()
