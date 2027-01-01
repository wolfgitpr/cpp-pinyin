using System.Linq;
using System.Runtime.InteropServices;
using Xunit;

namespace CppPinyin2.Tests
{
    /// <summary>
    /// The pooled package carries one managed BuildInfo for three RIDs. Linux sorts first when the pool job
    /// derives the name, so the recorded stem is <c>libcpp-pinyin2</c> while a Windows MSVC asset is
    /// <c>cpp-pinyin2.dll</c>. The loader must accept the exact recorded name first and then its one lib-prefix
    /// alias, without hardcoding either toolchain's spelling.
    /// </summary>
    public sealed class NativeLoaderTests
    {
        [Theory]
        [InlineData("libcpp-pinyin2", "libcpp-pinyin2", "cpp-pinyin2")]
        [InlineData("cpp-pinyin2", "cpp-pinyin2", "libcpp-pinyin2")]
        public void Candidate_stems_try_the_recorded_name_then_the_one_prefix_alias(string recorded, params string[] expected)
        {
            Assert.Equal(expected, NativeLoader.CandidateStems(recorded).ToArray());
        }

        [Fact]
        public void The_exact_name_lib_has_no_empty_alias()
        {
            // "lib" exactly has no stem after removing the prefix; keep it as the only candidate rather than
            // producing an empty file name.
            Assert.Equal(new[] { "lib" }, NativeLoader.CandidateStems("lib").ToArray());
        }

        [Theory]
        [InlineData("")]
        [InlineData("library")]
        [InlineData("lib.")]
        public void Empty_and_arbitrary_lib_prefixed_names_do_not_invent_aliases(string recorded)
        {
            string[] expected = recorded.Length == 0 ? new string[0] : new[] { recorded };
            Assert.Equal(expected, NativeLoader.CandidateStems(recorded).ToArray());
        }

        [Fact]
        public void Exact_recorded_name_in_every_directory_is_tried_before_any_alias()
        {
            string root = System.IO.Directory.CreateDirectory(
                System.IO.Path.Combine(System.IO.Path.GetTempPath(), "cpp-pinyin2-loader-order-" + System.Guid.NewGuid().ToString("N"))).FullName;
            string runtime = System.IO.Directory.CreateDirectory(System.IO.Path.Combine(root, "runtime")).FullName;
            try
            {
                string suffix = RuntimeInformation.IsOSPlatform(OSPlatform.Windows)
                    ? ".dll"
                    : RuntimeInformation.IsOSPlatform(OSPlatform.OSX) ? ".dylib" : ".so";
                string[] got = NativeLoader.CandidatePaths(new[] { root, runtime }, "libcpp-pinyin2").ToArray();
                string[] expected =
                {
                    System.IO.Path.Combine(root, "libcpp-pinyin2" + suffix),
                    System.IO.Path.Combine(runtime, "libcpp-pinyin2" + suffix),
                    System.IO.Path.Combine(root, "cpp-pinyin2" + suffix),
                    System.IO.Path.Combine(runtime, "cpp-pinyin2" + suffix),
                };
                Assert.Equal(expected, got);
            }
            finally
            {
                System.IO.Directory.Delete(root, recursive: true);
            }
        }
    }
}
