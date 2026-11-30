"""Build and delivery versions, sourced from the repository dependency lock."""
import json
from pathlib import Path
VERSIONS = json.loads((Path(__file__).resolve().parents[2]/'dependencies.lock.json').read_text())
AMW = VERSIONS['amw']
FASTDDS = VERSIONS['fastdds']
FASTCDR = VERSIONS['fastcdr']
GENERATOR = VERSIONS['fastdds_gen']
VSOMEIP = VERSIONS['vsomeip']
