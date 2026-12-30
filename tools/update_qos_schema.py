#!/usr/bin/env python3
"""Regenerate the QoS portions of all standalone schemas; --check detects drift."""
import sys
import copy
import argparse
import json
from pathlib import Path
sys.path.insert(0, str(Path(__file__).resolve().parent))
from amw_tool.ara_policy import SCHEMA as ARA_SCHEMA
from amw_tool.someip import SCHEMA as SOMEIP_SCHEMA
from amw_tool.fastdds import SCHEMA as FASTDDS_SCHEMA
from amw_tool.qos import scoped_schema, GROUP_SCOPES, ENDPOINT_SCOPES

def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--check', action='store_true')
    args=parser.parse_args()
    changed=[]
    source=json.loads((Path(__file__).resolve().parents[1]/"schemas/bundle.schema.json").read_text())
    for path in sorted((Path(__file__).resolve().parents[1]/'schemas').glob('*.schema.json')):
        original=path.read_text(encoding='utf-8'); schema=json.loads(original)
        definitions=copy.deepcopy(source['definitions'])
        schema['definitions']=definitions
        sequence=next(v for v in definitions['descriptor']['oneOf'] if v.get('properties',{}).get('kind',{}).get('const')=='sequence')
        sequence['properties']['element']={'allOf':[{'$ref':'#/definitions/descriptor'},{'not':{'type':'object','properties':{'kind':{'const':'array'}},'required':['kind']}}]}
        definitions['project']['properties']['project_id']['not']={'pattern':'^([Cc][Oo][Nn]|[Pp][Rr][Nn]|[Aa][Uu][Xx]|[Nn][Uu][Ll]|[Cc][Oo][Mm][1-9]|[Ll][Pp][Tt][1-9])$'}
        definitions['project']['properties']['ara_com']={'type':'boolean','default':False}
        interface=definitions['service']['properties']
        field=copy.deepcopy(definitions['event'])
        field['properties']['setter']={'type':'boolean'}
        field['required'].append('setter')
        interface['fields']={'type':'array','items':field}
        interface['events']['minItems']=0
        interface['methods']={'type':'object','additionalProperties':{
            'type':'object','properties':{k:{'$ref':'#/definitions/reference'} for k in ('request','response')},
            'required':['request','response'],'additionalProperties':False}}
        definitions['deployment']['properties']['binding']={'enum':['fastdds','vsomeip']}
        definitions['deployment']['properties']['ara']=ARA_SCHEMA
        definitions['deployment']['properties']['someip']=SOMEIP_SCHEMA
        definitions['deployment']['properties']['fastdds']=FASTDDS_SCHEMA
        definitions['policy']['required']=[]
        definitions['policy']['properties']['dds']=scoped_schema(ENDPOINT_SCOPES)
        definitions['instance']['properties']['qos']=scoped_schema(GROUP_SCOPES)
        definitions['deployment']['properties']['qos']=scoped_schema(GROUP_SCOPES)
        updated=json.dumps(schema,ensure_ascii=False,indent=2)+'\n'
        if updated!=original:
            changed.append(path.name)
            if not args.check:path.write_text(updated,encoding='utf-8')
    if args.check and changed:parser.exit(1,'stale QoS schemas: '+', '.join(changed)+'\n')

if __name__=='__main__':main()
