/* Checks JSON files against the schemas of this repository. The schemas use a part of JSON Schema. A keyword outside of it is
 * refused, so no rule is ever skipped. $ref names an entry of schemas/defs.json. */
#ifndef CORE_SCHEMA_H
#define CORE_SCHEMA_H

#include "core/json.h"

/* A schema of the folder schemas, by the text of its field schema: motech.rig/1 stands in motech.rig.1.schema.json. */
[[nodiscard]] const Json *schema_load(const char *schema);
/* Refuses the value with the place of its first break. */
void schema_check(const Json *value, const Json *schema, const char *at);
/* Checks one JSON file of a pack. A JSON file that no schema covers is refused. */
void schema_check_file(const char *path, Bytes data);
/* Whether the whole text has the form of a pattern: letters, ., classes, groups, | and the repeats ? * + {a,b}. */
[[nodiscard]] bool pattern_fits(const char *pattern, const char *value);

#endif
