# SPDX-License-Identifier: MPL-2.0
"""Converter cache writes: several processes writing the same file never trip over each other's temporary files
(each process's own name, an atomic rename), and no converter writes a fixed '<out>.tmp' any more."""
import glob
import multiprocessing
import os
import re
import sys
import tempfile
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import notebook_model as base  # noqa: E402


def writer(path, mark, rounds, errors):
    try:
        for i in range(rounds):
            base.atomic_write(path, (mark * 4096 + str(i)).encode())
            base.atomic_write(path + '.json', '{"n": %d}\n' % i)
    except Exception as e:  # pragma: no cover - the failure this test is about
        errors.put(repr(e))


class AtomicWriteTest(unittest.TestCase):
    def test_parallel_processes_same_file(self):
        with tempfile.TemporaryDirectory() as d:
            path = os.path.join(d, 'models', 'mod0123456789abcdef0123456789ab.szs')
            errors = multiprocessing.Queue()
            workers = [multiprocessing.Process(target=writer, args=(path, mark, 60, errors)) for mark in 'ab']
            for w in workers:
                w.start()
            for w in workers:
                w.join()
            self.assertTrue(errors.empty(), errors.get() if not errors.empty() else '')
            with open(path, 'rb') as f:
                data = f.read()
            self.assertIn(data[:1], (b'a', b'b'))
            self.assertTrue(data[:4096] in (b'a' * 4096, b'b' * 4096))  # whole: one writer's content, never a mix
            self.assertEqual(sorted(os.listdir(os.path.dirname(path))), sorted([os.path.basename(path), os.path.basename(path) + '.json']))  # no temporaries left

    def test_replace_waits_out_access_denied(self):
        # Windows: a rename over a file another process renames over (or reads) fails for a moment with "access
        # denied"; the write tries again, and gives up with the error only when it lasts
        from unittest import mock
        real = os.replace
        with tempfile.TemporaryDirectory() as d:
            path = os.path.join(d, 'out.json')
            calls = []

            def busy_twice(src, dst):
                calls.append(dst)
                if len(calls) <= 2:
                    raise PermissionError(13, 'Access is denied')
                return real(src, dst)
            with mock.patch.object(os, 'replace', side_effect=busy_twice):
                base.atomic_write(path, 'x')
            self.assertEqual(len(calls), 3)
            with open(path) as f:
                self.assertEqual(f.read(), 'x')
            with mock.patch.object(os, 'replace', side_effect=PermissionError(13, 'Access is denied')):
                with self.assertRaises(PermissionError):
                    base.replace_file(path, path + '.2', attempts=3, wait=0)
            with mock.patch.object(os, 'replace', side_effect=PermissionError(13, 'Access is denied')):
                with self.assertRaises(PermissionError):
                    base.atomic_write(path, 'y')
            self.assertEqual(sorted(os.listdir(d)), ['out.json'])  # the temporary is gone after a failed write

    def test_no_fixed_temporary_names(self):
        fixed = re.compile(r"""\+\s*['"]\.(json\.)?tmp['"]""")
        offenders = [p for p in glob.glob(os.path.join(HERE, '*.py')) if not os.path.basename(p).startswith('test_') and fixed.search(open(p, encoding='utf-8').read())]
        self.assertEqual(offenders, [])


if __name__ == '__main__':
    unittest.main()
