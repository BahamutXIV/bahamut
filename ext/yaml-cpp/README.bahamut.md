# YAML parser

Source-only subset of yaml-cpp 0.8.0, revision
`f7320141120f720aecc4c32be25586e7da9eb978` from
<https://github.com/jbeder/yaml-cpp>. The MIT license is in `LICENSE`.

Only `include/` and `src/` are compiled. Bahamut's `common/yaml_parser.h` wrapper
owns parsing and duplicate-key checks; gameplay records have no parser types.
