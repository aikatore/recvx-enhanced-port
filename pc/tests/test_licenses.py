#!/usr/bin/env python3
"""ctest licenses: every dependency CMake fetches (FetchContent_Declare in pc/CMakeLists.txt, pc/server/CMakeLists.txt,
pc/hub/CMakeLists.txt)
has its licence text in the build's licenses/ (the list at the end of pc/CMakeLists.txt, cmake/licenses.cmake), which
package.sh puts into each archive and the APK into its assets; every text there and in pc/licenses/ is listed in
THIRD_PARTY_NOTICES.md.   usage: test_licenses.py REPO_ROOT LICENSES_DIR"""
import os
import re
import sys

root, lic = sys.argv[1], sys.argv[2]
deps = set()
for f in ('pc/CMakeLists.txt', 'pc/server/CMakeLists.txt', 'pc/hub/CMakeLists.txt'):
    deps |= set(re.findall(r'FetchContent_Declare\((\w+)', open(os.path.join(root, f)).read()))
built = {n[:-4] for n in os.listdir(lic) if n.endswith('.txt')} if os.path.isdir(lic) else set()
kept = {n[:-4] for n in os.listdir(os.path.join(root, 'pc/licenses')) if n.endswith('.txt')}
notices = open(os.path.join(root, 'THIRD_PARTY_NOTICES.md')).read()
fails = [f'{d}: fetched, but no {lic}/{d}.txt (add its licence file to RECVX_LICENSES in pc/CMakeLists.txt)'
         for d in sorted(deps - built)]
fails += [f'licenses/{n}.txt: not listed in THIRD_PARTY_NOTICES.md' for n in sorted(built | kept)
          if f'`{n}.txt`' not in notices]
for f in fails:
    print('FAIL', f)
print(f'{len(deps)} fetched dependencies, {len(built)} licence texts in the build, {len(kept)} in pc/licenses: '
      + ('FAIL' if fails else 'ok'))
sys.exit(1 if fails else 0)
