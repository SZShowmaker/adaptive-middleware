import copy
import sys
import unittest
from pathlib import Path
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tools'))
from amw_tool.model import load_project,validate,ModelError,routes
from amw_tool.someip import normalize,configuration,max_size
ROOT=Path(__file__).resolve().parents[1]

class SomeipModelTest(unittest.TestCase):
    def setUp(self):self.bundle=load_project(ROOT/'examples/someip/project.cm.json')['bundle']
    def test_defaults_and_stability(self):
        b=copy.deepcopy(self.bundle);del b['deployment']['someip'];m=normalize(b)
        m['deployment']['someip']['services']['demo.Perception']['events']['1']['transport']='tcp'
        self.assertEqual(normalize(m),m)
        m['deployment']['instances'].reverse()
        self.assertEqual(normalize(m)['deployment']['someip'],m['deployment']['someip'])
        validate(m)
    def test_mixed_transports_and_effective_config(self):
        m=validate(self.bundle);r=routes(m,'monitor')
        self.assertEqual([x['someip']['transport'] for x in r],['tcp','udp'])
        self.assertTrue(all('qos' not in x for x in r))
        cfg=configuration(m,'monitor');self.assertEqual(len(cfg['services']),2)
        self.assertIn('reliable',cfg['services'][0]);self.assertIn('unreliable',cfg['services'][0])
        self.assertFalse(cfg['logging']['file']['enable'])
    def test_invalid_configs(self):
        cases=[('reserved ipc port',lambda s:s['instances']['camera_front']['ports']['perception'].update(tcp_port=31490)),
               ('group collision',lambda s:s['services']['demo.Perception']['events']['2'].update(eventgroup_id=1)),
               ('port collision',lambda s:s['instances']['camera_rear']['ports']['perception'].update(tcp_port=s['instances']['camera_front']['ports']['perception']['tcp_port'])),
               ('client collision',lambda s:s['instances']['monitor'].update(client_id=s['instances']['camera_front']['client_id'])),

               ('small queue',lambda s:s.update(endpoint_queue_bytes=1024)),
               ('unknown host',lambda s:s['instances']['monitor'].update(host='missing')),
               ('unknown field',lambda s:s.update(unknown=True)),
               ('bad multicast',lambda s:s['sd'].update(multicast='127.0.0.1')),
               ('offer expiry',lambda s:s['sd'].update(cyclic_offer_delay=3000)),
               ('routing host mismatch',lambda s:s['hosts']['local'].update(routing='absent'))]
        for label,mutate in cases:
            with self.subTest(label=label):
                b=copy.deepcopy(self.bundle);mutate(b['deployment']['someip'])
                with self.assertRaises(ModelError):validate(b)
    def test_dds_qos_rejected(self):
        for where in ['global','policy','instance']:
            b=copy.deepcopy(self.bundle)
            if where=='global':b['deployment']['qos']={'participant':{'name':'x'}}
            elif where=='instance':b['deployment']['instances'][0]['qos']={'participant':{'name':'x'}}
            else:b['deployment']['policies']['state']['reliability']='reliable'
            with self.subTest(where=where),self.assertRaises(ModelError):validate(b)
    def test_external_provider(self):
        self.bundle['deployment']['someip']['instances']['camera_front']['external']=True
        m=validate(self.bundle);self.assertEqual(len(configuration(m,'monitor')['services']),1)
        self.assertEqual(routes(m,'monitor')[0]['someip']['service_id'],20419)
    def test_large_udp(self):
        self.bundle['deployment']['someip']['services']['demo.Perception']['events']['1']['transport']='udp'
        self.bundle['types']['types'][1]['fields'][2]['type']['max_length']=1024
        with self.assertRaisesRegex(ModelError,'choose TCP'):validate(self.bundle)
    def test_generated_nested_codec(self):
        import tempfile,subprocess
        from amw_tool.generate import emit
        b=copy.deepcopy(self.bundle)
        b['types']['types'] += [
          {'id':'wire.Mode','version':'1.0.0','kind':'enum','enumerators':['Idle','Ready']},
          {'id':'wire.All','version':'1.0.0','kind':'struct','fields':[
            {'id':1,'name':'mode','type':{'ref':'wire.Mode','version':'1.0.0'}},
            {'id':2,'name':'name','type':{'kind':'string','max_length':8}},
            {'id':3,'name':'matrix','type':{'kind':'array','length':2,'element':{'kind':'array','length':2,'element':'int16'}}},
            {'id':4,'name':'names','type':{'kind':'sequence','max_length':2,'element':{'kind':'string','max_length':8}}}]}]
        with tempfile.TemporaryDirectory() as temp:
            root=Path(temp);emit(validate(b),root)
            (root/'probe.cpp').write_text(r'''#include "someip_wire.hpp"
#include <cassert>
int main(){using namespace amw_generated;wire_All v;v.mode=wire_Mode::Ready;v.name="A";v.matrix={{{-1,2},{3,4}}};v.names={"B"};
sw::Encoder out(99);encode(out,v);std::vector<uint8_t> golden={0,0,0,1,0,0,0,5,239,187,191,65,0,255,255,0,2,0,3,0,4,0,0,0,9,0,0,0,5,239,187,191,66,0};assert(out.data==golden);
wire_All copy;sw::Decoder in(golden.data(),golden.size());decode(in,copy);in.finish();assert(copy.name==v.name&&copy.names==v.names&&copy.matrix==v.matrix&&copy.mode==v.mode);
golden[3]=99;bool bad=false;try{sw::Decoder invalid(golden.data(),golden.size());decode(invalid,copy);}catch(const std::invalid_argument&){bad=true;}assert(bad);}
''')
            subprocess.run(['c++','-std=c++17','-I'+str(ROOT/'include'),'-I'+str(root/'generated'),str(root/'probe.cpp'),'-o',str(root/'probe')],check=True,capture_output=True)
            subprocess.run([str(root/'probe')],check=True,capture_output=True)
            b['deployment']['someip']['serialization'].update(byte_order='little',struct_length_bytes=2,
                sequence_length_bytes=2,string_length_bytes=1,enum_bytes=1,array_length_bytes=1)
            emit(validate(b),root)
            (root/'probe.cpp').write_text(r'''#include "someip_wire.hpp"
#include <cassert>
using namespace amw_generated;
template<class T> void check(T& v,std::vector<uint8_t> expected) {
    sw::Encoder out(99); encode(out,v); assert(out.data==expected);
    T copy{}; sw::Decoder in(expected.data(),expected.size()); decode(in,copy); in.finish();
    sw::Encoder second(99); encode(second,copy); assert(second.data==expected);
    for(size_t n=0;n<expected.size();++n) {
        try { sw::Decoder short_input(expected.data(),n); decode(short_input,copy); assert(false); }
        catch(const std::invalid_argument&) {}
    }
    for(int delta:{-1,1}){
        auto bad=expected; bad[1]+=delta; bad.push_back(0);
        try { sw::Decoder wrong_block(bad.data(),bad.size()); decode(wrong_block,copy); assert(false); }
        catch(const std::invalid_argument&) {}
    }
}
int main(){
    wire_All v; v.mode=wire_Mode::Ready; v.name="A"; v.matrix={{{-1,2},{3,4}}}; v.names={"B"};
    check(v,{0,26,1,5,239,187,191,65,0,10,4,255,255,2,0,4,3,0,4,0,0,6,5,239,187,191,66,0});
    demo_Frame frame{};frame.frame_id=0x01020304;frame.speed=1;frame.objects.push_back({5,2});
    check(frame,{0,24,4,3,2,1,0,0,0,0,0,0,128,63,0,10,0,8,5,0,0,0,0,0,0,64});
}
''')
            subprocess.run(['c++','-std=c++17','-I'+str(ROOT/'include'),'-I'+str(root/'generated'),str(root/'probe.cpp'),'-o',str(root/'probe')],check=True)
            subprocess.run([str(root/'probe')],check=True)

    def test_encoding_bounds_and_shared_group(self):
        profile=self.bundle['deployment']['someip']['serialization']
        for key,val in [('byte_order','native'),('struct_length_bytes',1),('sequence_length_bytes',1),
                        ('enum_bytes',True),('enum_bytes',1.0),('string_length_bytes',0)]:
            with self.subTest(key=key),self.assertRaises(ModelError):
                old=profile[key]
                profile[key]=val
                try:validate(self.bundle)
                finally:profile[key]=old
        profile['string_length_bytes']=1
        with self.assertRaisesRegex(ModelError,'string_length_bytes'):
            max_size(dict(kind='string',max_length=252),{},profile)
        profile['enum_bytes']=1
        with self.assertRaisesRegex(ModelError,'enum_bytes'):
            max_size(dict(ref='Mode',version='1'),{('Mode','1'):dict(kind='enum',enumerators=list(range(257)))},profile)
        self.bundle['deployment']['someip']['services']['demo.Perception']['events']['2'].update(transport='tcp',eventgroup_id=1)
        for service in configuration(validate(self.bundle),'monitor')['services']:
            self.assertEqual(service['eventgroups'],[{'eventgroup':1,'events':[32769,32770]}])

    def test_payload_lengths(self):
        m=validate(self.bundle)
        self.assertEqual(max_size({'kind':'string','max_length':10},m['types']),18)
        self.assertEqual(max_size({'kind':'sequence','max_length':3,'element':'uint16'},m['types']),10)


class SomeipDeliveryTest(unittest.TestCase):
    def test_delivery_without_dds_or_generator(self):
        import tempfile,json
        from amw_tool.cli import configuration
        from amw_tool.generate import generate,emit
        from amw_tool.package import profiles
        config=configuration()
        config={'vsomeip_delivery_sdks':config['vsomeip_delivery_sdks']}
        model=load_project(ROOT/'examples/someip/project.cm.json')
        with tempfile.TemporaryDirectory(prefix='amw someip delivery ') as temp:
            out=Path(temp)/'AmwKit';manifest=generate(model,out,config)
            self.assertEqual(manifest['binding'],'vsomeip')
            self.assertNotIn('generator_sha256',manifest)
            self.assertFalse((out/'generated/wire').exists())
            self.assertFalse((out/'metadata/qos.effective.json').exists())
            self.assertEqual(set(profiles(config,'vsomeip')),{'linux-x64','linux-arm64','windows-x64'})
            self.assertFalse(any('fastdds' in str(p) for p in (out/'dependencies').rglob('*')))
            self.assertIn('guide/SOMEIP.md',manifest['files'])
            self.assertEqual(json.loads((out/'someip_demo.amw.json').read_text()),model['bundle'])
            dds=Path(temp)/'dds';emit(load_project(ROOT/'examples/demo/project.cm.json'),dds)
            self.assertEqual((out/'generated/apps.hpp').read_bytes(),(dds/'generated/apps.hpp').read_bytes())
            self.assertEqual((out/'generated/types.hpp').read_bytes(),(dds/'generated/types.hpp').read_bytes())
            contract=json.loads((out/'metadata/someip-contract.json').read_text())
            self.assertEqual(contract['profile'],'someip-be-v1')
            self.assertEqual([r['transport'] for r in contract['instances']['monitor']],['tcp','udp'])
            (out/'guide/SOMEIP.md').write_text('local notes')
            with self.assertRaisesRegex(ModelError,'was edited'):generate(model,out,config)

if __name__=='__main__':unittest.main()
