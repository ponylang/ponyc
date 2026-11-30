# Mutation report schema

After running the `mutation-reports` test with the `debug` preset, run these commands from the repository root to validate reports against the pinned Stryker schema.

```bash
python3 -m pip install --target build/mutation-schema jsonschema==4.26.0
PYTHONPATH=build/mutation-schema python3 test/mutation-reports/check_reports.py --schema --fixture build/debug/mutation-reports/report-fixture --runner build/debug/pony-mutate
```
