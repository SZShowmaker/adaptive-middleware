"""Fast DDS payload contract. Business definitions are metadata in binary mode."""
SCHEMA = {'type': 'object', 'additionalProperties': False, 'properties': {
    'codec': {'enum': ['raw', 'amw1', 'pcb1']},
    'payload_mode': {'enum': ['binary', 'typed']},
    'max_payload_bytes': {'type': 'integer', 'minimum': 1, 'maximum': 16777216},
}}

def settings(deployment):
    return {'payload_mode': 'binary', 'max_payload_bytes': 1048576, **deployment.get('fastdds', {})}

def binary(deployment):
    return deployment['binding'] == 'fastdds' and settings(deployment)['payload_mode'] == 'binary'
