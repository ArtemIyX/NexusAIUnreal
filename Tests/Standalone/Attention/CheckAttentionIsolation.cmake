file(GLOB_RECURSE attention_core
    "${NEXUS_ROOT}/Source/NexusAttention/Public/Attention/*.h"
    "${NEXUS_ROOT}/Source/NexusAttention/Private/Attention/*.h"
    "${NEXUS_ROOT}/Source/NexusAttention/Private/Attention/*.cpp")
foreach(path IN LISTS attention_core)
    file(STRINGS "${path}" includes REGEX "^[ \t]*#[ \t]*include")
    foreach(line IN LISTS includes)
        string(TOLOWER "${line}" normalized)
        if(normalized MATCHES "(nexushearing|hearing|nexusstimulusbus|stimulusbus|modules|engine)[/\\\\]|coreminimal|uobject|blackboard|flecs")
            message(FATAL_ERROR "Attention core cannot consume external perception or engine data: ${path}: ${line}")
        endif()
    endforeach()
endforeach()
