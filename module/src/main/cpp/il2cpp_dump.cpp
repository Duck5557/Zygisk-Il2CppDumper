//
// Created by Perfare on 2020/7/4.
//

#include "il2cpp_dump.h"
#include <dlfcn.h>
#include <cstdlib>
#include <cstring>
#include <cinttypes>
#include <string>
#include <vector>
#include <sstream>
#include <fstream>
#include <unistd.h>
#include "xdl.h"
#include "log.h"
#include "il2cpp-tabledefs.h"
#include "il2cpp-class.h"

#define DO_API(r, n, p) r (*n) p

#include "il2cpp-api-functions.h"

#undef DO_API

static uint64_t il2cpp_base = 0;

void init_il2cpp_api(void *handle) {
#define DO_API(r, n, p) {                      \
    n = (r (*) p)xdl_sym(handle, #n, nullptr); \
    if(!n) {                                   \
        LOGW("api not found %s", #n);          \
    }                                          \
}

#include "il2cpp-api-functions.h"

#undef DO_API
}

std::string get_method_modifier(uint32_t flags) {
    std::stringstream outPut;
    auto access = flags & METHOD_ATTRIBUTE_MEMBER_ACCESS_MASK;
    switch (access) {
        case METHOD_ATTRIBUTE_PRIVATE:
            outPut << "private ";
            break;
        case METHOD_ATTRIBUTE_PUBLIC:
            outPut << "public ";
            break;
        case METHOD_ATTRIBUTE_FAMILY:
            outPut << "protected ";
            break;
        case METHOD_ATTRIBUTE_ASSEM:
        case METHOD_ATTRIBUTE_FAM_AND_ASSEM:
            outPut << "internal ";
            break;
        case METHOD_ATTRIBUTE_FAM_OR_ASSEM:
            outPut << "protected internal ";
            break;
    }
    if (flags & METHOD_ATTRIBUTE_STATIC) {
        outPut << "static ";
    }
    if (flags & METHOD_ATTRIBUTE_ABSTRACT) {
        outPut << "abstract ";
        if ((flags & METHOD_ATTRIBUTE_VTABLE_LAYOUT_MASK) == METHOD_ATTRIBUTE_REUSE_SLOT) {
            outPut << "override ";
        }
    } else if (flags & METHOD_ATTRIBUTE_FINAL) {
        if ((flags & METHOD_ATTRIBUTE_VTABLE_LAYOUT_MASK) == METHOD_ATTRIBUTE_REUSE_SLOT) {
            outPut << "sealed override ";
        }
    } else if (flags & METHOD_ATTRIBUTE_VIRTUAL) {
        if ((flags & METHOD_ATTRIBUTE_VTABLE_LAYOUT_MASK) == METHOD_ATTRIBUTE_NEW_SLOT) {
            outPut << "virtual ";
        } else {
            outPut << "override ";
        }
    }
    if (flags & METHOD_ATTRIBUTE_PINVOKE_IMPL) {
        outPut << "extern ";
    }
    return outPut.str();
}

bool _il2cpp_type_is_byref(const Il2CppType *type) {
    auto byref = type->byref;
    if (il2cpp_type_is_byref) {
        byref = il2cpp_type_is_byref(type);
    }
    return byref;
}

std::string dump_method(Il2CppClass *klass) {
    std::stringstream outPut;
    outPut << "\n\t// Methods\n";
    void *iter = nullptr;
    while (auto method = il2cpp_class_get_methods(klass, &iter)) {
        //TODO attribute
        if (method->methodPointer) {
            outPut << "\t// RVA: 0x";
            outPut << std::hex << (uint64_t) method->methodPointer - il2cpp_base;
            outPut << " VA: 0x";
            outPut << std::hex << (uint64_t) method->methodPointer;
        } else {
            outPut << "\t// RVA: 0x VA: 0x0";
        }
        /*if (method->slot != 65535) {
            outPut << " Slot: " << std::dec << method->slot;
        }*/
        outPut << "\n\t";
        uint32_t iflags = 0;
        auto flags = il2cpp_method_get_flags(method, &iflags);
        outPut << get_method_modifier(flags);
        //TODO genericContainerIndex
        auto return_type = il2cpp_method_get_return_type(method);
        if (_il2cpp_type_is_byref(return_type)) {
            outPut << "ref ";
        }
        auto return_class = il2cpp_class_from_type(return_type);
        outPut << il2cpp_class_get_name(return_class) << " " << il2cpp_method_get_name(method)
               << "(";
        auto param_count = il2cpp_method_get_param_count(method);
        for (int i = 0; i < param_count; ++i) {
            auto param = il2cpp_method_get_param(method, i);
            auto attrs = param->attrs;
            if (_il2cpp_type_is_byref(param)) {
                if (attrs & PARAM_ATTRIBUTE_OUT && !(attrs & PARAM_ATTRIBUTE_IN)) {
                    outPut << "out ";
                } else if (attrs & PARAM_ATTRIBUTE_IN && !(attrs & PARAM_ATTRIBUTE_OUT)) {
                    outPut << "in ";
                } else {
                    outPut << "ref ";
                }
            } else {
                if (attrs & PARAM_ATTRIBUTE_IN) {
                    outPut << "[In] ";
                }
                if (attrs & PARAM_ATTRIBUTE_OUT) {
                    outPut << "[Out] ";
                }
            }
            auto parameter_class = il2cpp_class_from_type(param);
            outPut << il2cpp_class_get_name(parameter_class) << " "
                   << il2cpp_method_get_param_name(method, i);
            outPut << ", ";
        }
        if (param_count > 0) {
            outPut.seekp(-2, outPut.cur);
        }
        outPut << ") { }\n";
        //TODO GenericInstMethod
    }
    return outPut.str();
}

std::string dump_property(Il2CppClass *klass) {
    std::stringstream outPut;
    outPut << "\n\t// Properties\n";
    void *iter = nullptr;
    while (auto prop_const = il2cpp_class_get_properties(klass, &iter)) {
        //TODO attribute
        auto prop = const_cast<PropertyInfo *>(prop_const);
        auto get = il2cpp_property_get_get_method(prop);
        auto set = il2cpp_property_get_set_method(prop);
        auto prop_name = il2cpp_property_get_name(prop);
        outPut << "\t";
        Il2CppClass *prop_class = nullptr;
        uint32_t iflags = 0;
        if (get) {
            outPut << get_method_modifier(il2cpp_method_get_flags(get, &iflags));
            prop_class = il2cpp_class_from_type(il2cpp_method_get_return_type(get));
        } else if (set) {
            outPut << get_method_modifier(il2cpp_method_get_flags(set, &iflags));
            auto param = il2cpp_method_get_param(set, 0);
            prop_class = il2cpp_class_from_type(param);
        }
        if (prop_class) {
            outPut << il2cpp_class_get_name(prop_class) << " " << prop_name << " { ";
            if (get) {
                outPut << "get; ";
            }
            if (set) {
                outPut << "set; ";
            }
            outPut << "}\n";
        } else {
            if (prop_name) {
                outPut << " // unknown property " << prop_name;
            }
        }
    }
    return outPut.str();
}

std::string dump_field(Il2CppClass *klass) {
    std::stringstream outPut;
    outPut << "\n\t// Fields\n";
    auto is_enum = il2cpp_class_is_enum(klass);
    void *iter = nullptr;
    while (auto field = il2cpp_class_get_fields(klass, &iter)) {
        //TODO attribute
        outPut << "\t";
        auto attrs = il2cpp_field_get_flags(field);
        auto access = attrs & FIELD_ATTRIBUTE_FIELD_ACCESS_MASK;
        switch (access) {
            case FIELD_ATTRIBUTE_PRIVATE:
                outPut << "private ";
                break;
            case FIELD_ATTRIBUTE_PUBLIC:
                outPut << "public ";
                break;
            case FIELD_ATTRIBUTE_FAMILY:
                outPut << "protected ";
                break;
            case FIELD_ATTRIBUTE_ASSEMBLY:
            case FIELD_ATTRIBUTE_FAM_AND_ASSEM:
                outPut << "internal ";
                break;
            case FIELD_ATTRIBUTE_FAM_OR_ASSEM:
                outPut << "protected internal ";
                break;
        }
        if (attrs & FIELD_ATTRIBUTE_LITERAL) {
            outPut << "const ";
        } else {
            if (attrs & FIELD_ATTRIBUTE_STATIC) {
                outPut << "static ";
            }
            if (attrs & FIELD_ATTRIBUTE_INIT_ONLY) {
                outPut << "readonly ";
            }
        }
        auto field_type = il2cpp_field_get_type(field);
        auto field_class = il2cpp_class_from_type(field_type);
        outPut << il2cpp_class_get_name(field_class) << " " << il2cpp_field_get_name(field);
        //TODO 获取构造函数初始化后的字段值
        if (attrs & FIELD_ATTRIBUTE_LITERAL && is_enum) {
            uint64_t val = 0;
            il2cpp_field_static_get_value(field, &val);
            outPut << " = " << std::dec << val;
        }
        outPut << "; // 0x" << std::hex << il2cpp_field_get_offset(field) << "\n";
    }
    return outPut.str();
}

std::string dump_type(const Il2CppType *type) {
    std::stringstream outPut;
    auto *klass = il2cpp_class_from_type(type);
    outPut << "\n// Namespace: " << il2cpp_class_get_namespace(klass) << "\n";
    auto flags = il2cpp_class_get_flags(klass);
    if (flags & TYPE_ATTRIBUTE_SERIALIZABLE) {
        outPut << "[Serializable]\n";
    }
    //TODO attribute
    auto is_valuetype = il2cpp_class_is_valuetype(klass);
    auto is_enum = il2cpp_class_is_enum(klass);
    auto visibility = flags & TYPE_ATTRIBUTE_VISIBILITY_MASK;
    switch (visibility) {
        case TYPE_ATTRIBUTE_PUBLIC:
        case TYPE_ATTRIBUTE_NESTED_PUBLIC:
            outPut << "public ";
            break;
        case TYPE_ATTRIBUTE_NOT_PUBLIC:
        case TYPE_ATTRIBUTE_NESTED_FAM_AND_ASSEM:
        case TYPE_ATTRIBUTE_NESTED_ASSEMBLY:
            outPut << "internal ";
            break;
        case TYPE_ATTRIBUTE_NESTED_PRIVATE:
            outPut << "private ";
            break;
        case TYPE_ATTRIBUTE_NESTED_FAMILY:
            outPut << "protected ";
            break;
        case TYPE_ATTRIBUTE_NESTED_FAM_OR_ASSEM:
            outPut << "protected internal ";
            break;
    }
    if (flags & TYPE_ATTRIBUTE_ABSTRACT && flags & TYPE_ATTRIBUTE_SEALED) {
        outPut << "static ";
    } else if (!(flags & TYPE_ATTRIBUTE_INTERFACE) && flags & TYPE_ATTRIBUTE_ABSTRACT) {
        outPut << "abstract ";
    } else if (!is_valuetype && !is_enum && flags & TYPE_ATTRIBUTE_SEALED) {
        outPut << "sealed ";
    }
    if (flags & TYPE_ATTRIBUTE_INTERFACE) {
        outPut << "interface ";
    } else if (is_enum) {
        outPut << "enum ";
    } else if (is_valuetype) {
        outPut << "struct ";
    } else {
        outPut << "class ";
    }
    outPut << il2cpp_class_get_name(klass); //TODO genericContainerIndex
    std::vector<std::string> extends;
    auto parent = il2cpp_class_get_parent(klass);
    if (!is_valuetype && !is_enum && parent) {
        auto parent_type = il2cpp_class_get_type(parent);
        if (parent_type->type != IL2CPP_TYPE_OBJECT) {
            extends.emplace_back(il2cpp_class_get_name(parent));
        }
    }
    void *iter = nullptr;
    while (auto itf = il2cpp_class_get_interfaces(klass, &iter)) {
        extends.emplace_back(il2cpp_class_get_name(itf));
    }
    if (!extends.empty()) {
        outPut << " : " << extends[0];
        for (int i = 1; i < extends.size(); ++i) {
            outPut << ", " << extends[i];
        }
    }
    outPut << "\n{";
    outPut << dump_field(klass);
    outPut << dump_property(klass);
    outPut << dump_method(klass);
    //TODO EventInfo
    outPut << "}\n";
    return outPut.str();
}

bool il2cpp_api_init(void *handle) {
    if (handle == nullptr) {
        LOGE("[stage=api] null libil2cpp handle");
        return false;
    }
    LOGI("[stage=api] resolving exported IL2CPP functions (handle=%p)", handle);
    init_il2cpp_api(handle);

    if (il2cpp_domain_get == nullptr || il2cpp_domain_get_assemblies == nullptr ||
        il2cpp_is_vm_thread == nullptr || il2cpp_thread_attach == nullptr ||
        il2cpp_assembly_get_image == nullptr || il2cpp_image_get_name == nullptr ||
        il2cpp_class_get_type == nullptr || il2cpp_class_get_name == nullptr ||
        il2cpp_class_get_namespace == nullptr || il2cpp_class_get_flags == nullptr ||
        il2cpp_class_is_valuetype == nullptr || il2cpp_class_is_enum == nullptr ||
        il2cpp_class_get_parent == nullptr || il2cpp_class_get_interfaces == nullptr ||
        il2cpp_class_get_fields == nullptr || il2cpp_class_get_properties == nullptr ||
        il2cpp_class_get_methods == nullptr || il2cpp_field_get_flags == nullptr ||
        il2cpp_field_get_type == nullptr || il2cpp_field_get_name == nullptr ||
        il2cpp_field_get_offset == nullptr || il2cpp_property_get_name == nullptr ||
        il2cpp_method_get_flags == nullptr || il2cpp_method_get_return_type == nullptr ||
        il2cpp_method_get_name == nullptr || il2cpp_method_get_param_count == nullptr ||
        il2cpp_method_get_param == nullptr || il2cpp_method_get_param_name == nullptr ||
        il2cpp_class_from_type == nullptr || il2cpp_class_get_type == nullptr ||
        il2cpp_class_get_name == nullptr) {
        LOGE("[stage=api] one or more required dump exports are missing");
        return false;
    }

    Dl_info dlInfo {};
    if (dladdr(reinterpret_cast<void *>(il2cpp_domain_get_assemblies), &dlInfo) != 0 &&
        dlInfo.dli_fbase != nullptr) {
        il2cpp_base = reinterpret_cast<uint64_t>(dlInfo.dli_fbase);
    }
    if (il2cpp_base == 0) {
        LOGE("[stage=api] unable to determine libil2cpp base address");
        return false;
    }
    LOGI("[stage=api] libil2cpp base=0x%" PRIx64, il2cpp_base);

    bool vmReady = false;
    for (int attempt = 1; attempt <= 60; ++attempt) {
        if (il2cpp_is_vm_thread(nullptr)) {
            vmReady = true;
            break;
        }
        if (attempt == 1 || attempt % 10 == 0) {
            LOGI("[stage=runtime] waiting for IL2CPP initialization (%d/60)", attempt);
        }
        sleep(1);
    }
    if (!vmReady) {
        LOGE("[stage=runtime] IL2CPP did not become ready within 60 seconds");
        return false;
    }

    auto domain = il2cpp_domain_get();
    if (domain == nullptr) {
        LOGE("[stage=runtime] il2cpp_domain_get returned null");
        return false;
    }
    if (il2cpp_thread_attach(domain) == nullptr) {
        LOGE("[stage=runtime] failed to attach dump thread to IL2CPP domain");
        return false;
    }
    LOGI("[stage=runtime] IL2CPP domain ready and dump thread attached");
    return true;
}

bool il2cpp_dump(const char *outDir) {
    if (outDir == nullptr || outDir[0] == '\\0') {
        LOGE("[stage=dump] output directory is empty");
        return false;
    }
    if (il2cpp_domain_get == nullptr || il2cpp_domain_get_assemblies == nullptr ||
        il2cpp_assembly_get_image == nullptr || il2cpp_image_get_name == nullptr) {
        LOGE("[stage=dump] required assembly exports are unavailable");
        return false;
    }

    LOGI("[stage=dump] collecting assemblies");
    size_t size = 0;
    auto domain = il2cpp_domain_get();
    if (domain == nullptr) {
        LOGE("[stage=dump] IL2CPP domain is null");
        return false;
    }
    auto assemblies = il2cpp_domain_get_assemblies(domain, &size);
    if (assemblies == nullptr || size == 0) {
        LOGE("[stage=dump] no assemblies returned (count=%zu)", size);
        return false;
    }
    LOGI("[stage=dump] found %zu assemblies", size);
    std::stringstream imageOutput;
    for (int i = 0; i < size; ++i) {
        if (assemblies[i] == nullptr) {
            LOGW("[stage=dump] assembly %zu is null; skipping", i);
            continue;
        }
        auto image = il2cpp_assembly_get_image(assemblies[i]);
        if (image == nullptr) {
            LOGW("[stage=dump] assembly image %zu is null; skipping", i);
            continue;
        }
        const char *imageName = il2cpp_image_get_name(image);
        imageOutput << "// Image " << i << ": "
                    << (imageName != nullptr ? imageName : "<unnamed>") << "\n";
    }
    std::vector<std::string> outPuts;
    if (il2cpp_image_get_class) {
        LOGI("Version greater than 2018.3");
        //使用il2cpp_image_get_class
        for (int i = 0; i < size; ++i) {
            if (assemblies[i] == nullptr) continue;
            auto image = il2cpp_assembly_get_image(assemblies[i]);
            if (image == nullptr) continue;
            const char *imageName = il2cpp_image_get_name(image);
            if (imageName == nullptr) imageName = "<unnamed>";
            std::stringstream imageStr;
            imageStr << "\n// Dll : " << imageName;
            auto classCount = il2cpp_image_get_class_count(image);
            for (int j = 0; j < classCount; ++j) {
                auto klass = il2cpp_image_get_class(image, j);
                if (klass == nullptr) {
                    LOGW("[stage=dump] null class at image %s index %zu", imageName, j);
                    continue;
                }
                auto type = il2cpp_class_get_type(const_cast<Il2CppClass *>(klass));
                if (type == nullptr) {
                    LOGW("[stage=dump] null type at image %s index %zu", imageName, j);
                    continue;
                }
                //LOGD("type name : %s", il2cpp_type_get_name(type));
                auto outPut = imageStr.str() + dump_type(type);
                outPuts.push_back(outPut);
            }
        }
    } else {
        LOGI("Version less than 2018.3");
        //使用反射
        if (il2cpp_get_corlib == nullptr || il2cpp_class_from_name == nullptr ||
            il2cpp_class_get_method_from_name == nullptr) {
            LOGE("[stage=reflection] required reflection exports are unavailable");
            return false;
        }
        auto corlib = il2cpp_get_corlib();
        if (corlib == nullptr) {
            LOGE("[stage=reflection] corlib image is unavailable");
            return false;
        }
        auto assemblyClass = il2cpp_class_from_name(corlib, "System.Reflection", "Assembly");
        if (assemblyClass == nullptr) {
            LOGE("[stage=reflection] System.Reflection.Assembly class not found");
            return false;
        }
        auto assemblyLoad = il2cpp_class_get_method_from_name(assemblyClass, "Load", 1);
        auto assemblyGetTypes = il2cpp_class_get_method_from_name(assemblyClass, "GetTypes", 0);
        if (assemblyLoad && assemblyLoad->methodPointer) {
            LOGI("Assembly::Load: %p", assemblyLoad->methodPointer);
        } else {
            LOGE("[stage=reflection] Assembly::Load is unavailable");
            return false;
        }
        if (assemblyGetTypes && assemblyGetTypes->methodPointer) {
            LOGI("Assembly::GetTypes: %p", assemblyGetTypes->methodPointer);
        } else {
            LOGE("[stage=reflection] Assembly::GetTypes is unavailable");
            return false;
        }
        typedef void *(*Assembly_Load_ftn)(void *, Il2CppString *, void *);
        typedef Il2CppArray *(*Assembly_GetTypes_ftn)(void *, void *);
        for (int i = 0; i < size; ++i) {
            if (assemblies[i] == nullptr) continue;
            auto image = il2cpp_assembly_get_image(assemblies[i]);
            if (image == nullptr) continue;
            std::stringstream imageStr;
            auto image_name = il2cpp_image_get_name(image);
            if (image_name == nullptr) continue;
            imageStr << "\n// Dll : " << image_name;
            //LOGD("image name : %s", image->name);
            auto imageName = std::string(image_name);
            auto pos = imageName.rfind('.');
            auto imageNameNoExt = imageName.substr(0, pos);
            auto assemblyFileName = il2cpp_string_new(imageNameNoExt.data());
            if (assemblyFileName == nullptr) {
                LOGW("[stage=reflection] failed to allocate assembly name for %s", image_name);
                continue;
            }
            auto reflectionAssembly = ((Assembly_Load_ftn) assemblyLoad->methodPointer)(nullptr,
                                                                                        assemblyFileName,
                                                                                        nullptr);
            if (reflectionAssembly == nullptr) {
                LOGW("[stage=reflection] Assembly::Load failed for %s", image_name);
                continue;
            }
            auto reflectionTypes = ((Assembly_GetTypes_ftn) assemblyGetTypes->methodPointer)(
                    reflectionAssembly, nullptr);
            if (reflectionTypes == nullptr) {
                LOGW("[stage=reflection] Assembly::GetTypes returned null for %s", image_name);
                continue;
            }
            auto items = reflectionTypes->vector;
            for (int j = 0; j < reflectionTypes->max_length; ++j) {
                if (items[j] == nullptr) continue;
                auto klass = il2cpp_class_from_system_type((Il2CppReflectionType *) items[j]);
                if (klass == nullptr) continue;
                auto type = il2cpp_class_get_type(klass);
                if (type == nullptr) continue;
                //LOGD("type name : %s", il2cpp_type_get_name(type));
                auto outPut = imageStr.str() + dump_type(type);
                outPuts.push_back(outPut);
            }
        }
    }
    LOGI("[stage=output] preparing dump output");
    const std::string outPath = std::string(outDir).append("/files/dump.cs");
    std::ofstream outStream(outPath, std::ios::out | std::ios::trunc);
    if (!outStream.is_open()) {
        LOGE("[stage=output] unable to open output file: %s", outPath.c_str());
        return false;
    }
    outStream << imageOutput.str();
    for (const auto &entry : outPuts) {
        outStream << entry;
    }
    outStream.flush();
    if (!outStream.good()) {
        LOGE("[stage=output] write failed for %s", outPath.c_str());
        outStream.close();
        return false;
    }
    outStream.close();
    if (outStream.fail()) {
        LOGE("[stage=output] close/flush failed for %s", outPath.c_str());
        return false;
    }

    std::ifstream verify(outPath, std::ios::binary | std::ios::ate);
    if (!verify.is_open()) {
        LOGE("[stage=output] unable to verify output file: %s", outPath.c_str());
        return false;
    }
    const std::streamoff outputSize = verify.tellg();
    verify.close();
    if (outputSize <= 0) {
        LOGE("[stage=output] dump file is empty: %s", outPath.c_str());
        return false;
    }
    LOGI("[stage=output] dump saved: %s (%lld bytes, %zu types, %zu assemblies)",
         outPath.c_str(), static_cast<long long>(outputSize), outPuts.size(), size);
    return true;
}