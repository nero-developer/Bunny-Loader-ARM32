#pragma once
#include <string>
#include <vector>
#include "Bridge/GameRuntime/Types.h"

namespace bl::il2cpp {

struct Signature {
    std::string returnType;
    std::string name;
    std::vector<std::string> paramTypes;
    std::vector<std::string> paramNames;
    bool valid = false;
};

Signature parseSignature(std::string_view text);

const MethodInfo* findMethodBySignature(Il2CppClass* cls, const Signature& sig,
                                        bool* ambiguous = nullptr,
                                        const MethodInfo** nameMismatch = nullptr);

std::string explainParamNames(const MethodInfo* m, const Signature& sig);

std::string describeMethod(const MethodInfo* m);

}
