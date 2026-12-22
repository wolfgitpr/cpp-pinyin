using System;
using System.Collections.Generic;
using System.Runtime.InteropServices;
using Xunit;

namespace CppPinyin2.Tests
{
    /// <summary>
    /// Regression coverage for the direct QueryOptions path: every public Query switch must still
    /// reach the native engine, each call must start from fresh option values, and unrequested
    /// candidate/reading collections must stay empty without sharing mutable state.
    /// </summary>
    public sealed class QueryOptionsTests
    {
        private static byte[] Bytes<T>(T value)
            where T : struct
        {
            int size = Marshal.SizeOf<T>();
            IntPtr buffer = Marshal.AllocHGlobal(size);
            try
            {
                Marshal.StructureToPtr(value, buffer, false);
                byte[] bytes = new byte[size];
                Marshal.Copy(buffer, bytes, 0, size);
                return bytes;
            }
            finally
            {
                Marshal.FreeHGlobal(buffer);
            }
        }

        [Fact]
        public void Direct_options_construction_is_byte_identical_to_native_init()
        {
            var nativeDefaults = new QueryOptions();
            NativeMethods.cppp2_query_opts_init(ref nativeDefaults);
            QueryOptions directDefaults = Engine.NewOptions(
                null!, "mandarin", Style.Default, OnError.Default, false, false, false, false);
            nativeDefaults.style = -1;
            nativeDefaults.on_error = 0;
            nativeDefaults.include_candidates = 0;
            nativeDefaults.v_to_u = 0;
            nativeDefaults.mark_neutral_as_5 = 0;
            nativeDefaults.include_reading = 0;
            Assert.Equal(Bytes(nativeDefaults), Bytes(directDefaults));

            var nativeSet = new QueryOptions();
            NativeMethods.cppp2_query_opts_init(ref nativeSet);
            nativeSet.style = -1;
            nativeSet.on_error = (int)OnError.Drop;
            nativeSet.include_candidates = 1;
            nativeSet.v_to_u = 1;
            nativeSet.mark_neutral_as_5 = 1;
            nativeSet.include_reading = 1;

            QueryOptions directSet = Engine.NewOptions(
                null!, "mandarin", Style.Default, OnError.Drop, true, true, true, true);
            Assert.Equal(Bytes(nativeSet), Bytes(directSet));
        }

        [Fact]
        public void Every_query_option_reaches_the_engine()
        {
            using var engine = new Engine("mandarin", RepoLayout.DictDirectory);

            Segment plain = Assert.Single(engine.Query("的", Style.Tone3));
            Assert.Equal("de", plain.Rendered);
            Assert.Empty(plain.Candidates);
            Assert.Empty(plain.Syllables);

            Segment neutralFive = Assert.Single(engine.Query("的", Style.Tone3, markNeutralAs5: true));
            Assert.Equal("de5", neutralFive.Rendered);

            Segment diaeresisAsV = Assert.Single(engine.Query("略", Style.Tone3));
            Assert.Equal("lve4", diaeresisAsV.Rendered);
            Segment diaeresisAsU = Assert.Single(engine.Query("略", Style.Tone3, vToU: true));
            Assert.Equal("l\u00fce4", diaeresisAsU.Rendered);

            Segment rich = Assert.Single(engine.Query(
                "的",
                Style.Tone3,
                includeCandidates: true,
                includeReading: true,
                markNeutralAs5: true));
            Assert.Equal(new[] { "de5", "di4", "di1", "di2" }, rich.Candidates);
            Assert.Single(rich.Syllables);
            Assert.Equal("d", rich.Syllables[0].Initial);
            Assert.Equal("e", rich.Syllables[0].Fin);

            IReadOnlyList<Segment> marked = engine.Query("abc\u4f60", Style.Tone3);
            Assert.Equal(2, marked.Count);
            Assert.NotEqual(0, marked[0].FailureKind);
            Assert.Equal("abc", marked[0].Rendered);
            Assert.Equal(new[] { "abc" }, marked[0].Candidates);
            Assert.Empty(marked[0].Syllables);
            Assert.Equal("\u4f60", marked[1].Text);
            Assert.Equal("ni3", marked[1].Rendered);

            IReadOnlyList<Segment> dropped = engine.Query("abc\u4f60", Style.Tone3, onError: OnError.Drop);
            Segment kept = Assert.Single(dropped);
            Assert.Equal("\u4f60", kept.Text);
            Assert.Equal("ni3", kept.Rendered);
            Assert.Equal(0, kept.FailureKind);
        }

        [Fact]
        public void Rich_options_do_not_leak_into_the_next_query()
        {
            using var engine = new Engine("mandarin", RepoLayout.DictDirectory);

            Segment rich = Assert.Single(engine.Query(
                "的",
                Style.Tone3,
                includeCandidates: true,
                includeReading: true,
                markNeutralAs5: true));
            Assert.Equal("de5", rich.Rendered);
            Assert.NotEmpty(rich.Candidates);
            Assert.Single(rich.Syllables);

            Segment plain = Assert.Single(engine.Query("的", Style.Tone3));
            Assert.Equal("de", plain.Rendered);
            Assert.Empty(plain.Candidates);
            Assert.Empty(plain.Syllables);
        }

        [Fact]
        public void Unrequested_collections_are_the_shared_immutable_empty_arrays()
        {
            using var engine = new Engine("mandarin", RepoLayout.DictDirectory);
            Segment plain = engine.Query("\u4f60\u597d", Style.Tone3)[0];
            Segment failed = engine.Query("abc\u4f60", Style.Tone3, includeReading: true)[0];

            Assert.Same(Array.Empty<string>(), plain.Candidates);
            Assert.Same(Array.Empty<Syllable>(), plain.Syllables);
            Assert.Same(Array.Empty<Syllable>(), failed.Syllables);
            Assert.Equal(new[] { "abc" }, failed.Candidates);
        }
    }
}
