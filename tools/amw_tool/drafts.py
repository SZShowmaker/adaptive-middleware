"""Crash-safe draft snapshots: publish one entry file after all dependencies exist.

Readers load the entry once, then immutable files. Previous revisions remain valid
for concurrent readers; only an explicit user cleanup should remove them.
"""
import os
import tempfile
import uuid
from pathlib import Path
from .jsonutil import dumps
from .model import object_, project_name


def _write(path, text):
    with path.open('x', encoding='utf-8') as stream:
        stream.write(text)
        stream.flush()
        os.fsync(stream.fileno())


def save_bundle(directory, bundle):
    # Drafts may be semantically incomplete, but must be structurally readable.
    object_(bundle, ['types', 'project', 'deployment'])
    for key in bundle:
        if not isinstance(bundle[key], dict):
            raise ValueError(key + ': expected object')
    project_name(bundle['project'].get('project_id'))
    object_(bundle['types'], ['format_version', 'types'])
    if bundle['types']['format_version'] != 1 or not isinstance(bundle['types']['types'], list):
        raise ValueError('invalid draft type library')
    texts = {key: dumps(value, ensure_ascii=False, indent=2)+'\n' for key, value in bundle.items()}
    directory = Path(directory)
    directory.mkdir(parents=True, exist_ok=True)
    revision = Path('.revisions')/uuid.uuid4().hex
    snapshot = directory/revision
    snapshot.mkdir(parents=True)
    _write(snapshot/'types.cmtypes.json', texts['types'])
    _write(snapshot/'deployment.json', texts['deployment'])
    entry = dumps({'format_version': 1,
                   'type_files': [(revision/'types.cmtypes.json').as_posix()],
                   'deployment_file': (revision/'deployment.json').as_posix(),
                   'model': bundle['project']}, ensure_ascii=False, indent=2)+'\n'
    fd, tmp = tempfile.mkstemp(prefix='.project-', suffix='.tmp', dir=directory)
    try:
        with os.fdopen(fd, 'w', encoding='utf-8') as stream:
            stream.write(entry)
            stream.flush()
            os.fsync(stream.fileno())
        os.replace(tmp, directory/'project.cm.json')
    finally:
        Path(tmp).unlink(missing_ok=True)
    return directory/'project.cm.json'
