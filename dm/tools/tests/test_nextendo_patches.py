"""Synthetic signed-catalog policy/IPS32/NSO tests; no console or game files."""
import base64
import copy
import hashlib
from pathlib import Path
import struct
import sys
import tempfile
from types import SimpleNamespace
import unittest
from unittest.mock import Mock, patch

REPO = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(REPO / 'dm/tools'))
import nextendo_patches as p
import nso
TITLE = '0100000000001000'; BUILD = '12' * 32

def catalog(offset=0x104, original=b'abcd', changed=b'WXYZ', rle=False):
    record = struct.pack('>IH', offset, 0 if rle else len(changed))
    record += struct.pack('>H', len(changed)) + changed[:1] if rle else changed
    data = b'IPS32' + record + b'EEOF'
    return {'revision':1,'patches':[{'id':'synthetic','title_id':TITLE,'build_id':BUILD,'module':'main',
        'patch_version':1,'offset_basis':'nso_header_included','enabled':True,'required_capabilities':['npln.ips32.v1'],
        'sha256':hashlib.sha256(data).hexdigest(),'ips32_base64':base64.b64encode(data).decode(),
        'guards':[{'offset':offset,'original_hex':original.hex(),'patched_hex':changed.hex()}]}]}

class NextendoPatchTests(unittest.TestCase):
    def test_exact_full_identity_preimages_and_original_preservation(self):
        image = bytearray(b'0000abcd0000'); saved = bytes(image)
        changed, ids = p.apply_image(image,TITLE,BUILD,catalog())
        self.assertEqual(changed, b'0000WXYZ0000'); self.assertEqual(ids,['synthetic']); self.assertEqual(image,saved)
        self.assertEqual(p.apply_image(image,TITLE,'12'*16+'34'*16,catalog()),(None,[]))
        self.assertEqual(p.apply_image(image,'0100000000002000',BUILD,catalog()),(None,[]))
        with self.assertRaises(ValueError): p.apply_image(b'0000abce0000',TITLE,BUILD,catalog())
    def test_disabled_patch_does_not_modify_image(self):
        doc=catalog(); doc['patches'][0]['enabled']=False
        self.assertEqual(p.apply_image(b'0000abcd0000',TITLE,BUILD,doc),(None,[]))
    def test_unknown_policy_digest_and_incomplete_guard_fail(self):
        for field, value in [('sha256','0'*64),('enabled',1),('guards',[]),('build_id','12'*16)]:
            with self.subTest(field=field):
                doc=catalog(); doc['patches'][0][field]=value
                with self.assertRaises(ValueError): p.validate_catalog(doc)
        # A patch in another format is left alone in the catalog, and refused only for the game build it is for
        for field, value in [('offset_basis','unknown'),('module','sdk'),('required_capabilities',[]),('patch_version',2)]:
            with self.subTest(field=field):
                doc=catalog(); doc['patches'][0][field]=value
                p.validate_catalog(doc)
                with self.assertRaises(ValueError): p.apply_image(b'0000abcd0000',TITLE,BUILD,doc)
                self.assertEqual(p.apply_image(b'0000abcd0000','0100000000002000',BUILD,doc),(None,[]))
        doc=catalog(); doc['patches'][0]['guards'][0]['patched_hex']='00'*4
        with self.assertRaises(ValueError): p.validate_catalog(doc)
    def test_overlapping_guard_and_conflicting_patches_rejected(self):
        doc=catalog(); doc['patches'][0]['guards']*=2
        with self.assertRaises(ValueError): p.validate_catalog(doc)
        doc=catalog(); other=copy.deepcopy(doc['patches'][0]); other['id']='conflicting'; doc['patches'].append(other)
        with self.assertRaises(ValueError): p.apply_image(b'0000abcd0000',TITLE,BUILD,doc)
    def test_rle_and_bounds_and_trailing_bytes(self):
        doc=catalog(changed=b'WWWW',rle=True)
        self.assertEqual(p.apply_image(b'0000abcd',TITLE,BUILD,doc)[0],b'0000WWWW')
        with self.assertRaises(ValueError): p.apply_image(b'0000abc',TITLE,BUILD,doc)
        for data in [b'IPS32EEOFextra',b'IPS32'+struct.pack('>IH',0,4)+b'WXYZEEOF',b'IPS32'+struct.pack('>IH',0x104,4)+b'WXY']:
            bad=catalog(); bad['patches'][0].update(ips32_base64=base64.b64encode(data).decode(),sha256=hashlib.sha256(data).hexdigest())
            with self.assertRaises(ValueError): p.validate_catalog(bad)
    def test_nso_copy_preserves_build_and_updates_segment_integrity(self):
        with tempfile.TemporaryDirectory() as folder:
            root=Path(folder); source=root/'main'; out=root/'online/main'
            header=bytearray(0x100); header[:4]=b'NSO0'; header[0x40:0x60]=bytes.fromhex(BUILD)
            chunks=[b'0000abcd',b'ro00',b'data']
            for i,(memory,chunk) in enumerate(zip([0,0x1000,0x2000],chunks)):
                struct.pack_into('<III',header,0x10+0x10*i,0x100+sum(map(len,chunks[:i])),memory,len(chunk))
                struct.pack_into('<I',header,0x60+4*i,len(chunk))
            original=header+b''.join(chunks); source.write_bytes(original)
            self.assertEqual(p.prepare_nso(source,out,TITLE,catalog()),['synthetic'])
            new=out.read_bytes(); self.assertEqual(source.read_bytes(),original)
            self.assertEqual(new[0x40:0x60],bytes.fromhex(BUILD)); self.assertEqual(new[0x104:0x108],b'WXYZ')
            self.assertEqual(new[0xa0:0xc0],hashlib.sha256(b'0000WXYZ').digest())
            with self.assertRaises(ValueError): p.prepare_nso(source,out,TITLE,catalog(offset=0x108,original=b'\0'*4))
    def test_zbic_main_with_and_without_a_signed_patch(self):
        with tempfile.TemporaryDirectory() as folder:
            source, out = Path(folder)/'main', Path(folder)/'online/main'
            text, stored = b'0000abcd' + b'\0'*24, b'ZBIC'
            header = bytearray(0x100); header[:4] = b'NSO0'; header[0x40:0x60] = bytes.fromhex(BUILD)
            struct.pack_into('<I', header, 0xc, (1 << 7) | 0x9)  # ZBIC text, with its hash checked
            struct.pack_into('<III', header, 0x10, 0x100, 0, len(text))
            struct.pack_into('<III', header, 0x20, 0x104, 0x1000, 0)
            struct.pack_into('<III', header, 0x30, 0x104, 0x1000, 0)
            struct.pack_into('<I', header, 0x60, len(stored))
            header[0xa0:0xc0] = hashlib.sha256(text).digest()
            original = header + stored; source.write_bytes(original)
            decode = Mock(return_value=text)
            with patch.dict(sys.modules, zbic=SimpleNamespace(decompress=decode)):
                self.assertEqual(p.prepare_nso(source,out,TITLE,{'revision':1,'patches':[]}), [])
                self.assertFalse(out.exists())
                self.assertEqual(p.prepare_nso(source,out,TITLE,catalog()), ['synthetic'])
            decode.assert_called_with(stored)
            self.assertEqual(source.read_bytes(), original)
            self.assertEqual(struct.unpack_from('<I', out.read_bytes(), 0xc)[0], 0x8)
            self.assertEqual(nso.read(out).image[:len(text)], b'0000WXYZ' + text[8:])
    def test_signed_document_rejects_duplicate_fields(self):
        with self.assertRaises(ValueError): p.strict_json('{"revision":1,"revision":2}')
    def test_no_network_fails_fast_without_a_cached_catalog(self):   # the build goes on without the patch (NextendoNeverBlocksTheBuild)
        import urllib.error
        with tempfile.TemporaryDirectory() as folder, patch.object(p.subprocess, 'check_output', return_value=b'swift'), \
             patch.object(p.urllib.request, 'urlopen', side_effect=urllib.error.URLError('offline')) as urlopen:
            key = hashlib.sha256((REPO / 'dm/tools/nextendo_verify.swift').read_bytes() + b'swift').hexdigest()[:24]
            (Path(folder) / ('verify-' + key)).write_bytes(b'')
            with self.assertRaises(OSError): p.verified_catalog(REPO, folder)
            self.assertLessEqual(urlopen.call_args.kwargs['timeout'], 5)


class NextendoNeverBlocksTheBuild(unittest.TestCase):
    """scripts/build_ipa_from_nsp.py nextendo_build: without Nextendo (no network, a silent server, an expired catalog) the build goes on, with a warned stage line"""
    def setUp(self):
        import contextlib, importlib.util, io
        spec = importlib.util.spec_from_file_location('build_ipa_from_nsp', REPO / 'scripts/build_ipa_from_nsp.py')
        assert spec is not None and spec.loader is not None
        self.nsp = importlib.util.module_from_spec(spec); spec.loader.exec_module(self.nsp)
        self.out = io.StringIO(); prog = self.nsp.Progress('json')
        for cm in (contextlib.redirect_stdout(self.out), patch.object(self.nsp.threading, 'Thread'), patch.object(self.nsp, 'PROG', prog)):
            cm.__enter__(); self.addCleanup(cm.__exit__, None, None, None)
        folder = tempfile.TemporaryDirectory(); self.addCleanup(folder.cleanup); self.root = Path(folder.name)
        (self.root / 'patched/nextendo').mkdir(parents=True); (self.root / 'patched/nextendo/main.patched.bin').write_bytes(b'old')

    def build(self):
        import json
        g = SimpleNamespace(id=TITLE)
        routes = self.nsp.nextendo_build('python3', REPO, self.root / 'ExeFS', self.root / 'patched', self.root, {}, self.root / 'logs', g)
        return routes, [e for e in map(json.loads, self.out.getvalue().splitlines()) if e['ev'] == 'stage_end']

    def test_offline_catalog_builds_without_the_patch(self):
        import urllib.error, nextendo_services
        services = self.root / 'nextendo-services'
        with patch.object(p, 'verified_catalog', side_effect=urllib.error.URLError('offline')), patch.object(p, 'prepare_nso') as prepare, \
             patch.object(nextendo_services, 'prepare', return_value=services):
            routes, ends = self.build()
        self.assertEqual(routes, services / 'routes.tsv'); prepare.assert_not_called()
        self.assertEqual([(e['name'], e['ok'], e.get('warn')) for e in ends], [('Nextendo game patch', True, True), ('Nextendo services', True, None)])
        self.assertFalse((self.root / 'patched/nextendo').exists())   # no current catalog vouches for the old copy

    def test_no_service_profile_builds_without_nextendo(self):
        import nextendo_services
        with patch.object(p, 'verified_catalog', side_effect=TimeoutError('timed out')), patch.object(nextendo_services, 'prepare', side_effect=TimeoutError('timed out')):
            routes, ends = self.build()
        self.assertIsNone(routes)
        self.assertEqual([(e['name'], e.get('warn')) for e in ends], [('Nextendo game patch', True), ('Nextendo services', True)])

    def test_a_patch_that_does_not_apply_builds_without_nextendo(self):
        import nextendo_services
        for error in (ValueError('Nextendo patch preimage differs from the exact game build'), ValueError('Unsupported signed patch policy for this game build')):
            with self.subTest(error=str(error)):
                self.out.truncate(0); self.out.seek(0)
                (self.root / 'patched/nextendo').mkdir(parents=True, exist_ok=True)
                with patch.object(p, 'verified_catalog', return_value={'revision': 1, 'patches': []}), patch.object(p, 'prepare_nso', side_effect=error), \
                     patch.object(nextendo_services, 'prepare') as services:
                    routes, ends = self.build()
                self.assertIsNone(routes); services.assert_not_called()   # no Nextendo mode: the game would go online without the patch it needs
                self.assertEqual([(e['name'], e['ok'], e.get('warn')) for e in ends], [('Nextendo game patch', True, True)])
                self.assertIn('built without Nextendo', ends[0]['summary'])
                self.assertFalse((self.root / 'patched/nextendo').exists())

if __name__ == '__main__': unittest.main()
