// [[nodiscard]] for public return values that must not be dropped (UTF conversion and G2p accessors).
// Unconditional: the library requires C++17, and MSVC reports an old __cplusplus unless /Zc:__cplusplus.
#define CPP_PINYIN2_NODISCARD [[nodiscard]]

// No CPP_PINYIN2_DEPRECATED macro: when a name must go, mark that declaration [[deprecated("use X instead")]].

// MSVC C4251/C4275: public types hold STL members, so consumers must use the same toolset family, CRT and STL
// as the DLL (a Debug/Release mismatch frees strings through the wrong heap). Scope is these two codes only.
#if defined(_MSC_VER)
#pragma warning(disable : 4251 4275)
#endif
