using System;
using System.Collections.Generic;
using System.IO;
using System.Reflection;
using System.Runtime.InteropServices;

namespace CppPinyin2
{
    /// <summary>
    /// Resolves the native library on the modern targets (net7.0 and net10.0), where
    /// <c>NativeLibrary.SetDllImportResolver</c> exists.
    /// <para>
    /// The package is expected to carry the library under <c>runtimes/&lt;rid&gt;/native/</c>. .NET 5+
    /// already probes that for <c>DllImport</c>, but a failure there surfaces as a bare
    /// <c>DllNotFoundException</c> with no context, and the documentation forbids that: the resolver
    /// looks in a short, named list of places and otherwise throws an exception naming them.
    /// </para>
    /// <para>
    /// Both targets this package ships (net7.0, net10.0) have the resolver hook, so the registration below
    /// is unconditional. It used to be wrapped in <c>#if !NETSTANDARD2_0</c> for the target that had no
    /// hook; that target was dropped on 2026-10-27 (D36 revoked), and a host without the hook would now
    /// need the library next to the assembly or on the OS search path, as
    /// <see cref="NativeLoader.DescribeMissingLibrary"/> explains.
    /// </para>
    /// </summary>
    internal static class NativeLoader
    {
        private static bool _registered;

        internal static void Register()
        {
            if (_registered)
            {
                return;
            }

            _registered = true;
            NativeLibrary.SetDllImportResolver(typeof(NativeLoader).Assembly, Resolve);
        }

        /// <summary>A message naming what was looked for and where, for a load failure.</summary>
        internal static string DescribeMissingLibrary()
        {
            var places = SearchPath();
            return "could not load the native library '" + NativeMethods.Library +
                   "'. Looked in: " + string.Join(", ", places) +
                   ". Build it (cmake) and place it next to the assembly, or install the package that " +
                   "carries it under runtimes/<rid>/native/.";
        }

        private static List<string> SearchPath()
        {
            var places = new List<string> { AppContext.BaseDirectory };
            string? rid = Rid();
            if (rid != null)
            {
                places.Add(Path.Combine(AppContext.BaseDirectory, "runtimes", rid, "native"));
            }

            return places;
        }

        private static string? Rid()
        {
            string? architecture = RuntimeInformation.ProcessArchitecture switch
            {
                Architecture.X64 => "x64",
                Architecture.X86 => "x86",
                Architecture.Arm64 => "arm64",
                Architecture.Arm => "arm",
                _ => null,
            };
            if (architecture == null)
            {
                return null;
            }

            if (RuntimeInformation.IsOSPlatform(OSPlatform.Windows))
            {
                return "win-" + architecture;
            }

            if (RuntimeInformation.IsOSPlatform(OSPlatform.OSX))
            {
                return "osx-" + architecture;
            }

            if (RuntimeInformation.IsOSPlatform(OSPlatform.Linux))
            {
                return "linux-" + architecture;
            }

            return null;
        }

        private static IntPtr Resolve(string libraryName, Assembly assembly, DllImportSearchPath? searchPath)
        {
            if (!string.Equals(libraryName, NativeMethods.Library, StringComparison.Ordinal))
            {
                return IntPtr.Zero; // not ours: let the runtime decide
            }

            foreach (string candidate in CandidatePaths(SearchPath(), NativeMethods.Library))
            {
                if (File.Exists(candidate) && NativeLibrary.TryLoad(candidate, out IntPtr handle))
                {
                    return handle;
                }
            }

            throw new CppPinyinException(DescribeMissingLibrary());
        }

        private static string NativeSuffix()
        {
            if (RuntimeInformation.IsOSPlatform(OSPlatform.Windows))
                return ".dll";
            if (RuntimeInformation.IsOSPlatform(OSPlatform.OSX))
                return ".dylib";
            return ".so";
        }

        /// <summary>
        /// Candidate full paths in probe order: the exact recorded stem in every search directory first,
        /// then the one toolchain-prefix alias in every directory. The old directory-major order let an
        /// unrelated alias beside the application shadow the package's exact library.
        /// </summary>
        internal static IEnumerable<string> CandidatePaths(IEnumerable<string> directories, string recorded)
        {
            string suffix = NativeSuffix();
            foreach (string stem in CandidateStems(recorded))
            {
                foreach (string directory in directories)
                {
                    if (Directory.Exists(directory))
                        yield return Path.Combine(directory, stem + suffix);
                }
            }
        }

        /// <summary>
        /// File-name stems to probe for the recorded DllImport name. The prefix differs by toolchain, not by
        /// platform contract: MSVC builds <c>cpp-pinyin2.dll</c>, MinGW builds <c>libcpp-pinyin2.dll</c>, ELF
        /// and Mach-O normally carry <c>lib</c>. A pooled nupkg necessarily records one BuildInfo for all RIDs
        /// (the managed assemblies must stay byte-identical), so the Windows asset and the recorded stem can
        /// legitimately disagree on that prefix. Try the exact recorded name first, then its one-prefix alias;
        /// never guess a different project/library name.
        /// </summary>
        internal static IEnumerable<string> CandidateStems(string recorded)
        {
            if (string.IsNullOrEmpty(recorded))
                yield break;
            yield return recorded;
            // Only this project's two generated stems are aliases. Arbitrary "lib..." words must not be
            // stripped into unrelated library names ("library" -> "rary").
            if (recorded == "libcpp-pinyin2")
                yield return "cpp-pinyin2";
            else if (recorded == "cpp-pinyin2")
                yield return "libcpp-pinyin2";
        }
    }
}
