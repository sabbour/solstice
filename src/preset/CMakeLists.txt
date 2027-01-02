find_package(Python3 COMPONENTS Interpreter REQUIRED)

file(GLOB_RECURSE preset_evidence_records CONFIGURE_DEPENDS
    "${PROJECT_SOURCE_DIR}/test-data/equator2-2.0.11/evidence/**/confirmed.json")
file(GLOB_RECURSE preset_evidence_exports CONFIGURE_DEPENDS
    "${PROJECT_SOURCE_DIR}/test-data/equator2-2.0.11/evidence/**/*.equatorpreset")

add_custom_target(solstice_verify_schema ALL
    COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/tools/schema/compile_schema.py"
        --check
        --schema "${PROJECT_SOURCE_DIR}/preset-schema/2.0.11.document.json"
        --groups "${PROJECT_SOURCE_DIR}/preset-schema/2.0.11.control-groups.json"
        --field-values "${PROJECT_SOURCE_DIR}/preset-schema/2.0.11.field-values.json"
        --evidence "${PROJECT_SOURCE_DIR}/test-data/equator2-2.0.11/evidence"
        --repo "${PROJECT_SOURCE_DIR}"
    DEPENDS
        "${PROJECT_SOURCE_DIR}/tools/schema/compile_schema.py"
        "${PROJECT_SOURCE_DIR}/tools/schema/control_groups.py"
        "${PROJECT_SOURCE_DIR}/preset-schema/2.0.11.document.json"
        "${PROJECT_SOURCE_DIR}/preset-schema/2.0.11.control-groups.json"
        "${PROJECT_SOURCE_DIR}/preset-schema/2.0.11.field-values.json"
        "${PROJECT_SOURCE_DIR}/preset-schema/2.0.11.field-contexts.json"
        "${PROJECT_SOURCE_DIR}/test-data/equator2-2.0.11/evidence/host-vst3.json"
        ${preset_evidence_records}
        ${preset_evidence_exports}
    VERBATIM
)

set(preset_generated_dir "${CMAKE_CURRENT_BINARY_DIR}/generated")
set(preset_baseline_source "${preset_generated_dir}/Baseline.cpp")
set(preset_baseline_manifest "${preset_generated_dir}/baseline-provenance.json")

add_custom_command(
    OUTPUT "${preset_baseline_source}" "${preset_baseline_manifest}"
    COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/tools/schema/compile_baseline.py"
        --schema "${PROJECT_SOURCE_DIR}/preset-schema/2.0.11.document.json"
        --fixture "${PROJECT_SOURCE_DIR}/test-data/equator2-2.0.11/init-mpe.equatorpreset"
        --output "${preset_baseline_source}"
        --manifest "${preset_baseline_manifest}"
    DEPENDS
        "${PROJECT_SOURCE_DIR}/tools/schema/compile_baseline.py"
        "${PROJECT_SOURCE_DIR}/preset-schema/2.0.11.document.json"
        "${PROJECT_SOURCE_DIR}/test-data/equator2-2.0.11/init-mpe.equatorpreset"
    VERBATIM
)

add_library(solstice_preset STATIC CurveFile.cpp EffectChainFile.cpp Preset.cpp MultiModPreset.cpp Structural.cpp Upgrade.cpp EffectPreset.cpp "${preset_baseline_source}")
add_dependencies(solstice_preset solstice_verify_schema)
target_include_directories(solstice_preset PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
