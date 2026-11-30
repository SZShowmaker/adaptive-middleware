"""Strict JSON output shared by persistence, API and generated metadata."""
import json

def dumps(value, **options):
    options["allow_nan"] = False
    return json.dumps(value, **options)
