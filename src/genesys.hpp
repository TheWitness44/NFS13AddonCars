// Genesys attribute data, same rules as genesys.py. Type 0x14 resources are schemas (class name, instance size, field
// table), and every instance in a type 0x15 resource starts with an import that points to its schema.
#pragma once

#include "bundle.hpp"

struct GenField {
    u64 type = 0;        // schema of the field's type (import), 0 if none
    u32 typeHash = 0, nameHash = 0, size = 0, offset = 0, flags = 0;
};

struct GenSchema {
    std::string name;
    u32 size = 0;
    std::vector<GenField> fields;
};

struct GenInstance {
    u32 offset;
    u64 schema;
    const GenSchema* info;
};

class GenSchemas {
public:
    explicit GenSchemas(const Bundle& b);
    const GenSchema* Get(u64 id);

private:
    std::unordered_map<u64, const Resource*> res_;
    std::unordered_map<u64, std::unique_ptr<GenSchema>> cache_;
};

// replaces r's data (without the import table) and imports
void SetBody(Resource& r, Bytes body, const std::vector<Import>& imports);
// Replaces r's data with a changed and extended version of it (without the import table), plus an import {schema,
// offset} for every instance we added.
void SetGrownBody(Resource& r, Bytes body, const std::vector<std::pair<u64, u32>>& added);

// where the instances start in a type 0x15 resource, sorted by offset
std::vector<GenInstance> GenInstances(const Resource& r, GenSchemas& schemas);
