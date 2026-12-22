using System;
using System.Collections.Generic;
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
