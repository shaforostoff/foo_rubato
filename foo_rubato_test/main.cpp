// Checks the strings the component writes into people's files.
//
// bpmcore_test covers the measurements; this covers what becomes of them. The
// two are separate programs because this one needs pfc for pfc::string8 and
// pfc::format_float, and bpmcore deliberately has no host in it.
//
// It links fb2k_pfc and bpmcore alone - not the foobar2000 SDK - so there is
// no host to initialise and nothing to install. That is only possible because
// bpm_key_format.h was kept clear of the preferences page; anything that
// reaches for a cfg_var belongs on the other side of that line.

#include <pfc/pfc.h>

#include <bpmcore/bpmcore.h>

#include "../foo_rubato/bpm_key_format.h"
#include "../foo_rubato/bpm_tag_fields.h"
#include "../foo_rubato/mp4_tmpo.h"
#include "../foo_rubato/bpm_track_result.h"

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace
{
	int g_checks = 0, g_failures = 0;

	void check(bool ok, const char * what)
	{
		g_checks++;
		if (!ok) { std::fprintf(stderr, "FAIL: %s\n", what); g_failures++; }
	}

	void check_str(const pfc::string8 & got, const char * want, const char * what)
	{
		g_checks++;
		if (std::strcmp(got.get_ptr(), want) != 0)
		{
			std::fprintf(stderr, "FAIL: %s\n  got  \"%s\"\n  want \"%s\"\n",
			             what, got.get_ptr(), want);
			g_failures++;
		}
	}

	//! For the tooltip, whose prose is not the thing under test - the figures
	//! in it are, and where they sit relative to one another.
	void check_has(const pfc::string8 & got, const char * want, const char * what)
	{
		g_checks++;
		if (std::strstr(got.get_ptr(), want) == nullptr)
		{
			std::fprintf(stderr, "FAIL: %s\n  wanted \"%s\" somewhere in:\n%s\n",
			             what, want, got.get_ptr());
			g_failures++;
		}
	}

	//! Where `want` starts, or -1. Two of these order a pair of lines.
	long at(const pfc::string8 & got, const char * want)
	{
		const char * found = std::strstr(got.get_ptr(), want);
		return found == nullptr ? -1 : (long) (found - got.get_ptr());
	}

	//! A result standing in for one measured track.
	bpmcore::key_analysis sample()
	{
		bpmcore::key_analysis k;
		k.ok = true;
		k.tuning_cents = -19.8;
		k.tuning_r = 0.61;
		k.tuning_ok = true;
		k.near_wrap = false;
		k.best.root = 2; k.best.minor = true; k.best.score = 0.866;   // Dm
		k.candidates[0].root = 2;  k.candidates[0].minor = true;  k.candidates[0].score = 0.866;
		k.candidates[1].root = 0;  k.candidates[1].minor = false; k.candidates[1].score = 0.702;
		k.candidates[2].root = 7;  k.candidates[2].minor = true;  k.candidates[2].score = 0.701;
		k.candidate_count = 3;
		k.margin = 0.164;
		k.confidence = bpmcore::key_confidence_high;
		k.major_fraction = 0.40;
		k.mode_switches = 7;
		k.mode_windows = 55;
		k.time_keys[0].root = 2; k.time_keys[0].minor = true;  k.time_keys[0].score = 0.866;   // Dm
		k.time_keys[1].root = 5; k.time_keys[1].minor = false; k.time_keys[1].score = 0.650;   // F
		k.time_shares[0] = 0.62; k.time_shares[1] = 0.27;
		k.time_key_count = 2;
		return k;
	}
}

namespace
{
	//! An MP4 file held in memory, for mp4_set_tmpo.
	struct memory_mp4 : mp4_io
	{
		std::vector<unsigned char> bytes;
		std::uint64_t size() override { return bytes.size(); }
		bool read(std::uint64_t o, void * b, std::size_t n) override
		{
			if (o + n > bytes.size()) return false;
			std::memcpy(b, bytes.data() + o, n);
			return true;
		}
		bool write(std::uint64_t o, const void * b, std::size_t n) override
		{
			if (o + n > bytes.size()) bytes.resize((std::size_t) (o + n));
			std::memcpy(bytes.data() + o, b, n);
			return true;
		}
	};

	std::string box(const char * type, const std::string & payload)
	{
		const std::uint32_t n = (std::uint32_t) (payload.size() + 8);
		std::string out;
		out += (char) (n >> 24); out += (char) (n >> 16); out += (char) (n >> 8); out += (char) n;
		out += std::string(type, 4);
		return out + payload;
	}

	//! ftyp, moov{trak?, udta{meta{hdlr, ilst{----}}}, trak?}, then padding of
	//! `pad` bytes (none if 0) and an mdat - the layout foobar2000 writes, with
	//! switches to break it.
	memory_mp4 make_mp4(std::size_t pad, bool trak_after_udta = false, bool with_mdat = true)
	{
		const std::string ilst = box("ilst", box("----", std::string(20, 'x')));
		const std::string meta = box("meta", std::string(4, '\0') + box("hdlr", std::string(25, '\0')) + ilst);
		const std::string udta = box("udta", meta);
		const std::string trak = box("trak", std::string(40, 't'));
		const std::string moov = box("moov", trak_after_udta ? udta + trak : trak + udta);
		std::string file = box("ftyp", std::string("M4A \0\0\0\0", 8)) + moov;
		if (pad) file += box("free", std::string(pad - 8, '\0'));
		if (with_mdat) file += box("mdat", std::string(64, 'a'));
		memory_mp4 m;
		m.bytes.assign(file.begin(), file.end());
		return m;
	}

	//! Where the mdat box starts, or 0.
	std::size_t mdat_at(const memory_mp4 & m)
	{
		for (std::size_t p = 0; p + 8 <= m.bytes.size(); )
		{
			const unsigned char * b = m.bytes.data() + p;
			const std::uint32_t n = (b[0] << 24) | (b[1] << 16) | (b[2] << 8) | b[3];
			if (std::memcmp(b + 4, "mdat", 4) == 0) return p;
			if (n < 8) return 0;
			p += n;
		}
		return 0;
	}

	void check_tmpo()
	{
		// Inserted into padding: the audio stays exactly where it was.
		{
			memory_mp4 m = make_mp4(100);
			const std::size_t audio = mdat_at(m), size = m.bytes.size();
			check(mp4_set_tmpo(m, 129) == mp4_tmpo_inserted, "tmpo, inserted into padding");
			check(mdat_at(m) == audio && m.bytes.size() == size, "tmpo, audio not moved");
			check(mp4_set_tmpo(m, 129) == mp4_tmpo_unchanged, "tmpo, second write unchanged");
			check(mp4_set_tmpo(m, 130) == mp4_tmpo_updated, "tmpo, rewritten in place");
			check(mdat_at(m) == audio && m.bytes.size() == size, "tmpo, still not moved");
		}
		// Padding of exactly 26 bytes is used up; 30 would leave a runt.
		{
			memory_mp4 m = make_mp4(26);
			const std::size_t audio = mdat_at(m);
			check(mp4_set_tmpo(m, 90) == mp4_tmpo_inserted && mdat_at(m) == audio, "tmpo, padding used up");
			memory_mp4 r = make_mp4(30);
			check(mp4_set_tmpo(r, 90) == mp4_tmpo_no_room, "tmpo, refuses to leave a 4-byte runt");
		}
		// moov last in the file: it grows, and there is nothing after it to move.
		{
			memory_mp4 m = make_mp4(0, false, false);
			const std::size_t size = m.bytes.size();
			check(mp4_set_tmpo(m, 101) == mp4_tmpo_inserted && m.bytes.size() == size + 26,
			      "tmpo, moov at end of file");
			check(mp4_set_tmpo(m, 101) == mp4_tmpo_unchanged, "tmpo, found again after growing");
		}
		// Refusals: no padding before the audio, tags not at the end of moov.
		{
			memory_mp4 m = make_mp4(0);
			const std::vector<unsigned char> before = m.bytes;
			check(mp4_set_tmpo(m, 101) == mp4_tmpo_no_room && m.bytes == before, "tmpo, no padding, untouched");
			memory_mp4 t = make_mp4(100, true);
			const std::vector<unsigned char> tbefore = t.bytes;
			check(mp4_set_tmpo(t, 101) == mp4_tmpo_no_room && t.bytes == tbefore, "tmpo, tags mid-moov, untouched");
			memory_mp4 junk;
			junk.bytes.assign(64, 0x5a);
			check(mp4_set_tmpo(junk, 101) == mp4_tmpo_not_mp4, "tmpo, not an MP4");
		}
	}
}

int main()
{
	check_tmpo();

	const bpmcore::key_analysis k = sample();

	// --- the tag schema, exactly as key-detection-feature-plan.md sets it out
	check_str(bpm_format_key(k), "Dm", "KEY");
	check_str(bpm_format_key_candidates(k), "Dm:0.866 C:0.702 Gm:0.701", "KEYCANDIDATES");
	check_str(bpm_format_key_pair(k), "Dm/F", "KEYS, the two keys held longest");
	{
		bpmcore::key_analysis one = k;
		one.time_key_count = 1;
		check_str(bpm_format_key_pair(one), "Dm", "KEYS, second key too brief");
		bpmcore::key_analysis short_track = k;
		short_track.time_key_count = 0;
		check_str(bpm_format_key_pair(short_track), "Dm", "KEYS, too short to follow");

		// A parallel pair shares a letter, whichever needs fewer accidentals.
		bpmcore::key_analysis p = k;
		p.time_keys[0].root = 8; p.time_keys[0].minor = false;
		p.time_keys[1].root = 8; p.time_keys[1].minor = true;
		check_str(bpm_format_key_pair(p), "Ab/Abm", "KEYS, Ab with its parallel minor");
		std::swap(p.time_keys[0], p.time_keys[1]);
		check_str(bpm_format_key_pair(p), "Abm/Ab", "KEYS, Abm first");
		p.time_keys[0].root = 1; p.time_keys[0].minor = true;
		p.time_keys[1].root = 1; p.time_keys[1].minor = false;
		check_str(bpm_format_key_pair(p), "C#m/C#", "KEYS, C# with its parallel minor");
		p.time_keys[1].root = 4; p.time_keys[1].minor = false;
		check_str(bpm_format_key_pair(p), "C#m/E", "KEYS, a relative pair keeps its spelling");
		p.time_keys[0].root = 8; p.time_keys[0].minor = true;
		p.time_keys[1].root = 11; p.time_keys[1].minor = false;
		check_str(bpm_format_key_pair(p), "G#m/B", "KEYS, G#m beside its relative");
		p.time_key_count = 1;
		check_str(bpm_format_key_pair(p), "G#m", "KEYS, G#m alone");

		// KEY is spelt as KEYS spells it, when KEYS names it.
		bpmcore::key_analysis q = k;
		q.best.root = 8; q.best.minor = true;                          // G#m
		q.time_keys[0].root = 8; q.time_keys[0].minor = false;         // Ab
		q.time_keys[1].root = 8; q.time_keys[1].minor = true;          // Abm
		check_str(bpm_format_key(q), "Abm", "KEY, Abm when KEYS says Ab/Abm");
		check_str(bpm_format_key_column(q), "Abm (high)", "key column follows KEY");
		q.best.root = 1; q.best.minor = false;                         // Db
		q.time_keys[0].root = 1; q.time_keys[0].minor = false;
		q.time_keys[1].root = 1; q.time_keys[1].minor = true;
		check_str(bpm_format_key(q), "C#", "KEY, C# when KEYS says C#/C#m");
		q.time_keys[1].root = 10; q.time_keys[1].minor = true;         // Db/Bbm
		check_str(bpm_format_key(q), "Db", "KEY, Db beside its relative");
		q.best.root = 8; q.best.minor = true;
		q.time_keys[0].root = 8; q.time_keys[0].minor = false;
		q.time_keys[1].root = 3; q.time_keys[1].minor = false;         // KEYS Ab/Eb
		check_str(bpm_format_key(q), "G#m", "KEY, G#m when KEYS does not name it");
		q.time_keys[1].root = 8; q.time_keys[1].minor = true;
		q.time_key_count = 1;
		check_str(bpm_format_key(q), "G#m", "KEY, G#m when KEYS holds one key");
	}
	check_str(bpm_format_key_confidence(k), "high", "KEYCONFIDENCE");
	check_str(bpm_format_mode_balance(k), "40% major, 7 switches", "MODEBALANCE");
	check_str(bpm_format_tuning(k), "-19.8", "TUNING");

	// --- the standard key slot, per container, as foobar2000 was observed to
	// write each name: only the spaced name becomes TKEY, and MP4 wants the
	// lower-case freeform atom.
	check_str(bpm_initial_key_field("D:\\chacarera\\x (D).mp3"), "INITIAL KEY", "key slot, mp3");
	check_str(bpm_initial_key_field("file://D:\\a.b\\Volare.M4A"), "initialkey", "key slot, m4a, dotted folder");
	check_str(bpm_initial_key_field("D:\\x.flac"), "INITIALKEY", "key slot, flac");
	check_str(bpm_initial_key_field("D:\\x.opus"), "INITIALKEY", "key slot, opus");
	check_str(bpm_initial_key_field("D:\\mp3\\noext"), "INITIALKEY", "key slot, no extension");
	check_str(bpm_initial_key_field("D:\\x.cue|D:\\x.mp3"), "INITIAL KEY", "key slot, after a separator");

	// --- the detected dance as GENRE, into an empty one only, and only when
	// the classifier is sure
	check_str(pfc::string8(bpm_genre_to_write(nullptr, "Tango", 0.99, "Other")), "Tango", "genre, none there");
	check_str(pfc::string8(bpm_genre_to_write("", "Vals", 0.98, "Other")), "Vals", "genre, empty, at the cutoff");
	check_str(pfc::string8(bpm_genre_to_write("  ", "Milonga", 1.0, "Other")), "Milonga", "genre, blank");
	check(bpm_genre_to_write(nullptr, "Tango", 0.956, "Other") == nullptr, "genre, not for Volare's 0.956");
	check(bpm_genre_to_write(nullptr, "Other", 1.0, "Other") == nullptr, "genre, not for Other");
	check(bpm_genre_to_write(nullptr, "", 1.0, "Other") == nullptr, "genre, not when nothing was measured");
	check(bpm_genre_to_write("Pop", "Tango", 1.0, "Other") == nullptr, "genre, never replaces one");
	check(bpm_genre_to_write("Tango", "Vals", 1.0, "Other") == nullptr, "genre, not even a tango one");
	check_str(pfc::string8(bpm_meter_for_genre("Tango")), "4/4", "METER, tango");
	check_str(pfc::string8(bpm_meter_for_genre(" vals ")), "3/4", "METER, vals, any case");
	check_str(pfc::string8(bpm_meter_for_genre("MILONGA")), "2/4", "METER, milonga");
	check(bpm_meter_for_genre("Tango Vals") == nullptr, "METER, not a compound genre");
	check(bpm_meter_for_genre("Pop") == nullptr, "METER, not another genre");
	check(bpm_meter_for_genre("") == nullptr && bpm_meter_for_genre(nullptr) == nullptr, "METER, no genre");

	// --- whose attribution a field carries
	check(bpm_attribution_of("Rubato;v=0.2.0", "Rubato") == bpm_attribution_ours, "attribution, ours");
	check(bpm_attribution_of("Rubato", "Rubato") == bpm_attribution_ours, "attribution, bare name");
	check(bpm_attribution_of("RubatoX;v=1", "Rubato") == bpm_attribution_foreign, "attribution, longer name");
	check(bpm_attribution_of("ForestBasedKey;v=5.2.36;p=AUTO;l=false", "Rubato") == bpm_attribution_foreign,
	      "attribution, beaTunes");
	check(bpm_attribution_of("", "Rubato") == bpm_attribution_none, "attribution, empty");
	check(bpm_attribution_of(nullptr, "Rubato") == bpm_attribution_none, "attribution, missing");

	// A 1943 side reading 19.8 cents flat is simply at A=435 and wants nothing
	// done to it; the alternative, that the transfer runs slow, is offered
	// behind it along with the semitone wrap.
	check_str(bpm_format_retune_candidates(k, 1943),
	          "+0.00%@A=435 +1.15%@A=440", "RETUNECANDIDATES at A=435");

	// RETUNE is only what the results window's menu picked, by place in that list.
	check_str(bpm_format_retune(k, 1943, -1), "", "no pick, no RETUNE");
	check_str(bpm_format_retune(k, 1943, 0), "+0.00% to A=435", "first pick");
	check_str(bpm_format_retune(k, 1943, 1), "+1.15% to A=440", "second pick");
	check_str(bpm_format_retune(k, 1943, 2), "", "a pick past the list writes nothing");
	check_str(bpm_format_retune_column(k, 1943, 1), "+1.15%@A=440", "the Retune column");
	check_str(bpm_format_retune_column(k, 1943, -1), "", "a blank Retune column");
	// Picking a pitch for several rows: each its own best candidate at it.
	check(bpm_retune_pick_for_target(k, 1943, bpmcore::retune_a440) == 1, "A=440 is second in 1943");
	check(bpm_retune_pick_for_target(k, 1950, bpmcore::retune_a440) == 0, "A=440 is first in 1950");
	check(bpm_retune_pick_for_target(k, 1960, bpmcore::retune_a435) == -1, "no A=435 in 1960");
	check(bpm_retune_pick_target(k, 1943, 1) == bpmcore::retune_a440, "a pick's pitch");
	check(bpm_retune_pick_target(k, 1943, -1) == -1, "no pick, no pitch");

	// The same measurement in 1950 is more likely a transfer running slow,
	// so A=440 leads; A=435 is still offered to 1952, behind it.
	check_str(bpm_format_retune_candidates(k, 1950),
	          "+1.15%@A=440 +0.00%@A=435", "1950: A=440 first, A=435 behind");
	// From 1953 A=435 is gone and A=442 comes in.
	check_str(bpm_format_retune_candidates(k, 1960), "+1.15%@A=440 +1.61%@A=442",
	          "1960: A=440 and A=442");

	// Nothing to say, so nothing written - and the caller removes the field.
	check_str(bpm_format_retune(k, 0, 0), "", "no year, no retune");
	check_str(bpm_format_retune(k, 1976, 0), "", "1976 is past the window");

	// --- the results window
	check_str(bpm_format_key_column(k), "Dm (high)", "key column");
	check_str(bpm_format_tuning_column(k), "-19.8 c", "tuning column");

	// --- every field blank on a track nothing could be measured from
	bpmcore::key_analysis none;
	check(!none.ok, "a default key_analysis is not ok");
	check_str(bpm_format_key(none), "", "no key");
	check_str(bpm_format_key_candidates(none), "", "no candidates");
	check_str(bpm_format_key_pair(none), "", "no KEYS");
	check_str(bpm_format_key_confidence(none), "", "no confidence");
	check_str(bpm_format_mode_balance(none), "", "no mode balance");
	check_str(bpm_format_tuning(none), "", "no tuning");
	check_str(bpm_format_retune(none, 1943, 0), "", "no retune");
	check_str(bpm_format_key_column(none), "", "no key column");
	check_str(bpm_format_tuning_column(none), "", "no tuning column");

	// --- a measurement too uncertain to report
	bpmcore::key_analysis vague = sample();
	vague.tuning_ok = false;
	check_str(bpm_format_tuning(vague), "", "an uncertain offset is not written");
	check_str(bpm_format_retune(vague, 1943, 0), "",
	          "no retune is suggested from an offset that is not trusted");
	check_str(bpm_format_tuning_column(vague), "?", "but the window says so");

	// --- near the wrap, where the key can land a semitone out
	bpmcore::key_analysis wrapped = sample();
	wrapped.tuning_cents = 47.3;
	wrapped.near_wrap = true;
	check_str(bpm_format_tuning_column(wrapped), "+47.3 c (!)", "the wrap is marked");
	// This is where the semitone wraps earn their place: at 47.3 cents the
	// offset itself is 67 cents from A=435, too far to offer, while the same
	// grid read a semitone down is only 33 cents out and is the likeliest
	// answer of the three.
	check_str(bpm_format_retune(wrapped, 1943, 0), "+1.92% to A=435",
	          "near the wrap the correction goes the other way");
	check_str(bpm_format_retune_candidates(wrapped, 1943),
	          "+1.92%@A=435 -2.70%@A=440 +3.09%@A=440", "all three wraps");

	// --- a track too short for the mode to be tracked
	bpmcore::key_analysis brief = sample();
	brief.major_fraction = -1;
	brief.mode_switches = -1;
	check_str(bpm_format_mode_balance(brief), "", "an untracked mode writes nothing");
	bpmcore::key_analysis one_switch = sample();
	one_switch.mode_switches = 1;
	check_str(bpm_format_mode_balance(one_switch), "40% major, 1 switch", "one switch");

	// --- a mode that never moves reports the dominant and subdominant
	bpmcore::key_analysis still = sample();
	still.major_fraction = 0;
	still.mode_switches = 0;
	still.dominant_share = 0.18;
	still.subdominant_share = 0.09;
	check_str(bpm_format_mode_balance(still), "18% dominant (9% subdominant)", "0% major");
	still.major_fraction = 1;
	check_str(bpm_format_mode_balance(still), "18% dominant (9% subdominant)", "100% major");
	still.major_fraction = 0.996;
	check_str(bpm_format_mode_balance(still), "18% dominant (9% subdominant)",
	          "a balance that rounds to 100%");
	still.major_fraction = 0.006;
	still.mode_switches = 1;
	check_str(bpm_format_mode_balance(still), "1% major, 1 switch", "1% major is a balance");
	still.major_fraction = 1;
	still.mode_switches = 0;
	still.dominant_share = 0.004;
	still.subdominant_share = 0;
	check_str(bpm_format_mode_balance(still), "100% major, 0 switches",
	          "both shares 0%: the balance as it was");
	still.subdominant_share = 0.01;
	check_str(bpm_format_mode_balance(still), "0% dominant (1% subdominant)",
	          "one share above 0%");
	still.major_fraction = 0;
	still.dominant_share = -1;
	check_str(bpm_format_mode_balance(still), "0% major, 0 switches",
	          "no dominant share: the balance as it was");

	// --- keys are spelt by their signature, not by whatever is a semitone up
	bpmcore::key_analysis flat = sample();
	flat.best.root = 10; flat.best.minor = false;
	check_str(bpm_format_key(flat), "Bb", "Bb, not A#");
	flat.best.root = 3; flat.best.minor = false;
	check_str(bpm_format_key(flat), "Eb", "Eb, not D#");
	flat.best.root = 8; flat.best.minor = false;
	check_str(bpm_format_key(flat), "Ab", "Ab, not G#");

	// --- the sign is most of the meaning of a correction
	check_str(bpm_format_signed(1.7234, 2), "+1.72", "a positive correction is signed");
	check_str(bpm_format_signed(-1.7234, 2), "-1.72", "a negative one keeps its sign");
	check_str(bpm_format_signed(0.0, 2), "+0.00", "zero reads as no correction");
	check_str(bpm_format_signed(-0.001, 2), "+0.00",
	          "and so does a value that rounds to it from below");

	// --- the year, which is where the retune suggestion comes from
	check(bpm_year_from_tag("1941") == 1941, "a bare year");
	check(bpm_year_from_tag("1941-03-12") == 1941, "an ISO date");
	check(bpm_year_from_tag("12/03/1941") == 1941, "a day-first date");
	check(bpm_year_from_tag("1941-03-12 (reissued 1998)") == 1941,
	      "the first year wins, which on a reissue is the recording");
	check(bpm_year_from_tag("") == 0, "an empty date");
	check(bpm_year_from_tag(nullptr) == 0, "a missing date");
	check(bpm_year_from_tag("n/a") == 0, "a date with no digits in it");
	check(bpm_year_from_tag("12") == 0, "too few digits to be a year");
	check(bpm_year_from_tag("Track 03 of 1941 sessions") == 1941,
	      "a year embedded in prose, with a smaller number before it");
	check(bpm_year_from_tag("3012") == 0, "a four digit number that is not a year");

	// --- the tuning column's tooltip
	//
	// The prose is not under test and would be brittle if it were. What is
	// under test is that the figures reaching the reader are the same ones
	// that reach the RETUNE tags, that both reference pitches appear where the
	// era allows both, and that the order is the one suggest_retune ranked.
	{
		bpmcore::key_analysis t = k;   // -19.8 cents, which is A=435 exactly

		const pfc::string8 wartime = bpm_format_tuning_tooltip(t, 1941);
		check_has(wartime, "-19.8 cents from A=440", "the tooltip opens with the measurement");
		check_has(wartime, "+0.00%  to A=435", "and offers the pitch the side was cut at");
		check_has(wartime, "+1.15%  to A=440", "and the correction to concert pitch");
		check(at(wartime, "to A=435") < at(wartime, "to A=440"),
		      "1941 ranks A=435 first, which is what the era prior is for");
		check_has(wartime, "in range for 1941", "and says why there are two");
		check(std::strchr(wartime.get_ptr(), '\r') == nullptr,
		      "line ends are bare, so the Win32 side owns the CRLF");

		// Past the changeover A=440 leads, with A=435 still behind it to 1952.
		const pfc::string8 postwar = bpm_format_tuning_tooltip(t, 1952);
		check_has(postwar, "+1.15%  to A=440", "1952 corrects towards A=440");
		check(at(postwar, "to A=440") < at(postwar, "to A=435"),
		      "and ranks A=435 behind it");

		// From 1953 A=435 is gone and A=442 is offered beside A=440.
		const pfc::string8 modern = bpm_format_tuning_tooltip(t, 1953);
		check(at(modern, "to A=435") < 0, "1953 does not offer A=435");
		check_has(modern, "to A=442", "1953 offers A=442");

		// The same offset with no year is not a retune suggestion; it is a
		// measurement with nothing to measure it against.
		const pfc::string8 undated = bpm_format_tuning_tooltip(t, 0);
		check_has(undated, "no recording year", "an undated file says so");
		check(at(undated, "%  to A=") < 0, "and suggests nothing");
		check_has(undated, "ORIGINALDATE", "but says what would fix it");

		// Near the wrap there are three, and the reason is the measurement's
		// own ambiguity rather than the era's.
		t.tuning_cents = -47.3;
		t.near_wrap = true;
		const pfc::string8 near_wrap = bpm_format_tuning_tooltip(t, 1941);
		check_has(near_wrap, "semitone wrap", "a near-wrap tooltip warns about the key");
		check_has(near_wrap, "-3.00%  to A=440", "and carries the wrapped correction");
		check_has(near_wrap, "cannot tell a semitone apart", "and says where it came from");

		// Nothing measured, nothing to say about corrections.
		t = k;
		t.tuning_ok = false;
		const pfc::string8 unmeasured = bpm_format_tuning_tooltip(t, 1941);
		check_has(unmeasured, "No steady pitch", "an unmeasured track explains itself");
		check(at(unmeasured, "%  to A=") < 0, "and offers no correction");

		// A track the analysis declined has no tooltip at all, rather than an
		// empty box following the pointer around.
		t = k;
		t.ok = false;
		check(bpm_format_tuning_tooltip(t, 1941).is_empty(),
		      "a track with no analysis has no tooltip");
	}

	// --- the same thing as the whole row carries it
	//
	// Which is how it is actually shown: a report-mode list view offers its
	// tooltip by item, so the tuning cell alone was never asked for.
	{
		bpmcore::key_analysis tuned;
		tuned.ok = true;
		tuned.tuning_ok = true;
		tuned.tuning_cents = -19.8;
		const char * const title = "Corrientes y Esmeralda";

		const pfc::string8 row = bpm_format_row_tooltip(title, false, tuned, 1941);
		check_has(row, title, "the row tooltip names the row it belongs to");
		check_has(row, "+0.00%  to A=435", "and carries the tuning paragraph");
		check(at(row, title) < at(row, "-19.8 cents"),
		      "with the title first, where it introduces the rest");
		check_has(row, "Esmeralda\n\nTuning", "and a blank line between the two");

		// Nothing to explain and a title the column already shows in full: a
		// tooltip here would say back what is on the screen.
		bpmcore::key_analysis absent;
		absent.ok = false;
		check(bpm_format_row_tooltip(title, false, absent, 1941).is_empty(),
		      "an unanalysed row with a title that fits has no tooltip");

		// The one thing the control's own tooltip did, which this replaces.
		const pfc::string8 clipped = bpm_format_row_tooltip(title, true, absent, 1941);
		check_str(clipped, title, "a clipped title alone is the whole tooltip");
		check(at(clipped, "\n") < 0, "with no trailing blank line after it");

		// A row with no title still explains its tuning rather than going
		// silent, which is what an empty TITLE tag would otherwise do.
		const pfc::string8 untitled = bpm_format_row_tooltip("", false, tuned, 1941);
		check_has(untitled, "-19.8 cents", "a row with no title still explains itself");
		check(untitled.get_ptr()[0] != '\n', "and does not open with a blank line");
	}

	std::printf("foo_rubato_test: %d checks, %d failures\n", g_checks, g_failures);
	return g_failures == 0 ? 0 : 1;
}
