# Release Notes

## Contents

- [Release v2.2.1](#release-v221)
   - [New features](#new-features)
   - [Bug fixes](#bug-fixes)
   - [Known issues](#known-issues)
   - [Compatibility](#compatibility)
- [Release v2.2.0](#release-v220)
   - [New features](#new-features-1)
   - [Bug fixes](#bug-fixes-1)
   - [Known issues](#known-issues-1)
   - [Compatibility](#compatibility-1)
- [Release v1.0.0](#release-v100)
   - [New features](#new-features-2)
   - [Bug fixes](#bug-fixes-2)
   - [Known issues](#known-issues-2)
   - [Compatibility](#compatibility-2)

## Release v2.2.1
- Release tag: `NRF-EDGEAI-RELEASE-2.2.1`
- Release date: 09 April 2026
- Internal release commit: `2e7626e4b9d0bd84c5a07251da0d91927ab83cff`  

Scope of this release is based on repository history from `NRF-EDGEAI-RELEASE-2.2.0` through the `NRF-EDGEAI-RELEASE-2.2.1` tag.

### New features
- Support Axon driver version 1.1.0

### Bug fixes
- Fixed argument handling in positive and negative sigma crossing rate feature extraction functions (`nrf_edgeai_feature_pscr`, `nrf_edgeai_feature_nscr`) across all supported integer and float types.
- Fixed type casting for `sigma_factor` and `lag` parameters in time-domain DSP feature extraction functions to correctly use the declared `nrf_dsp_sigma_factor_t` and `uint8_t` types.
- Refactored DSP clipping functions for Q63-to-Q31 and Q63-to-Q15 fixed-point conversions to ensure correct saturation behavior.

### Known issues
- No additional critical known issues were identified at the `NRF-EDGEAI-RELEASE-2.2.1` cut.

### Compatibility
- Nordic Edge AI Lab solutions version: 2.2.0 - 2.2.1
- Axon driver version: 1.1.0

## Release v2.2.0
- Release tag: `NRF-EDGEAI-RELEASE-2.2.0`  
- Release date: 06 March 2026
- Internal release commit: `7a38f672a9e71949ba5f0ff43acbc7e865fb89f5`  

Scope of this release is based on repository history from `RELEASE-NRF-EDGEAI-1.0.0` through the `NRF-EDGEAI-RELEASE-2.2.0` tag.

### New features
- Added Axon model support across the nRF Edge AI library, including model type handling and runtime integration alongside existing Neuton support.
- Added inference lifecycle APIs for initialization and deinitialization
- Added custom-domain feature extraction and improved audio mel processing and wake-word decoding flow.

### Bug fixes
- Fixed Doxygen warnings and cleaned up documentation issues.

### Known issues
- No additional critical known issues were identified at the `NRF-EDGEAI-RELEASE-2.2.0` cut.

### Compatibility
- Nordic Edge AI Lab solutions version: 2.2.0
- Axon driver version: 0.7.0 - 1.0.1

## Release v1.0.0
- Release tag: `RELEASE-NRF-EDGEAI-1.0.0`   
- Release date: 05 Dec 2025
- Internal release commit: `9501cebe17ec8d404298f8657fa3549c3ce5c453` 

### New features
- Initial project release based on Neuton libc project.

### Bug fixes
- No bug fixes were performed.

### Known issues
- No critical known issues were identified at the `RELEASE-NRF-EDGEAI-1.0.0` cut.

### Compatibility
- Nordic Edge AI Lab solutions version: 1.0.0
