#ifndef __BPM_KEY_FORMAT_H__
#define __BPM_KEY_FORMAT_H__

#include <cmath>

#include <pfc/pfc.h>

#include <bpmcore/bpmcore.h>

// How the tuning and key measurements are written out, for both the tags and
// the results window.
//
// Split from bpm_result_format.h, which reaches the preferences page through
// format_bpm.h and so cannot be built without the whole foobar2000 SDK. These
// need pfc and bpmcore and nothing else, which is what lets foo_rubato_test
// check the exact strings that reach people's files - and those strings are
// the deliverable here, not an implementation detail.
//
// Every one of these returns an empty string where there is nothing to say,
// and every caller treats an empty string as "do not write this tag, and
// remove one already there". A field that survives a rescan it no longer
// describes is worse than a missing field.

//! A signed number with a fixed number of decimals.
//!
//! pfc::format_float never writes a leading plus, and these figures are read
//! as corrections, where the direction is most of the meaning.
inline pfc::string8 bpm_format_signed(double value, unsigned precision)
{
	pfc::string8 out;
	// Guarded against a value that rounds to zero from below: "-0.00%" is a
	// correction in a direction, and there isn't one.
	const double rounded = std::floor(value * std::pow(10.0, (double) precision) + 0.5);
	if (rounded >= 0) out << "+";
	out << pfc::format_float(rounded == 0 ? 0.0 : value, 0, precision);
	return out;
}

//! Cents from A=440, to one decimal. Blank when the measurement is too
//! uncertain to mean anything, which is a track with no stable pitch in it.
inline pfc::string8 bpm_format_tuning(const bpmcore::key_analysis & key)
{
	pfc::string8 out;
	if (key.ok && key.tuning_ok) out << pfc::format_float(key.tuning_cents, 0, 1);
	return out;
}

//! The two keys KEYS names, or fewer. Returns how many.
inline int bpm_key_pair_members(const bpmcore::key_analysis & key, const bpmcore::key_candidate * k[2])
{
	int n = 0;
	for (int i = 0; i < key.time_key_count && i < 2; i++)
		if (key.time_keys[i].root >= 0) k[n++] = &key.time_keys[i];
	return n;
}

//! The single best key, or blank.
//!
//! Spelt the way KEYS spells it when KEYS names it too, so one file never
//! carries G#m in KEY and Ab/Abm in KEYS. The cost is that the spelling of a
//! key can depend on the key beside it: G#m alone, Abm beside Ab.
inline pfc::string8 bpm_format_key(const bpmcore::key_analysis & key)
{
	pfc::string8 out;
	if (!key.ok || key.best.root < 0) return out;
	const bpmcore::key_candidate * k[2];
	if (bpm_key_pair_members(key, k) == 2)
		for (int i = 0; i < 2; i++)
			if (k[i]->root == key.best.root && k[i]->minor == key.best.minor)
			{
				out << bpmcore::key_name_beside(key.best.root, key.best.minor,
				                                k[1 - i]->root, k[1 - i]->minor);
				return out;
			}
	out << bpmcore::key_name(key.best.root, key.best.minor);
	return out;
}

//! All three candidates with their correlations - "Dm:0.866 C:0.702 Gm:0.701".
//!
//! Not a consolation prize for the ones that lost. The first is right 79% of
//! the time and the true key is somewhere in the three 95% of the time, so
//! this is where the rest of what was measured is.
inline pfc::string8 bpm_format_key_candidates(const bpmcore::key_analysis & key)
{
	pfc::string8 out;
	if (!key.ok) return out;
	for (int i = 0; i < key.candidate_count; i++)
	{
		if (key.candidates[i].root < 0) continue;
		if (!out.is_empty()) out << " ";
		out << bpmcore::key_name(key.candidates[i].root, key.candidates[i].minor)
		    << ":" << pfc::format_float(key.candidates[i].score, 0, 3);
	}
	return out;
}

//! The two keys the song spends longest in, slash-separated, longest first -
//! "Cm/C" - for a player that shows one short field.
//!
//! One key when the second holds too little of the track to count, and the
//! reported key alone when the track was too short to follow over time. The
//! first is not always KEY: with a confident whole-track profile KEY keeps the
//! profile's answer, while this says where the song actually sat.
inline pfc::string8 bpm_format_key_pair(const bpmcore::key_analysis & key)
{
	pfc::string8 out;
	if (!key.ok) return out;
	if (key.time_key_count <= 0) return bpm_format_key(key);
	const bpmcore::key_candidate * k[2];
	const int n = bpm_key_pair_members(key, k);
	if (n == 1) out << bpmcore::key_name(k[0]->root, k[0]->minor);
	// A parallel pair shares a letter - "Ab/Abm", not "Ab/G#m".
	if (n == 2)
		out << bpmcore::key_name_beside(k[0]->root, k[0]->minor, k[1]->root, k[1]->minor) << "/"
		    << bpmcore::key_name_beside(k[1]->root, k[1]->minor, k[0]->root, k[0]->minor);
	return out;
}

inline pfc::string8 bpm_format_key_confidence(const bpmcore::key_analysis & key)
{
	pfc::string8 out;
	if (key.ok) out << bpmcore::key_confidence_name(key.confidence);
	return out;
}

//! Whether MODEBALANCE would read "0% major" or "100% major", which says the
//! mode never moved and nothing about where the song went instead. Not when
//! the dominant and subdominant would both read 0% too: then the song went
//! nowhere, and "0% major" says more than "0% dominant (0% subdominant)".
inline bool bpm_mode_never_moves(const bpmcore::key_analysis & key)
{
	return key.dominant_share >= 0 &&
	       (key.major_fraction < 0.005 || key.major_fraction >= 0.995) &&
	       (key.dominant_share >= 0.005 || key.subdominant_share >= 0.005);
}

//! "40% major, 7 switches" - which of the relative pair held the track, and
//! how often it changed hands. Where that would be 0% or 100% major,
//! "18% dominant (9% subdominant)" instead: the share of the track spent on
//! the key's dominant and subdominant. Blank on a track too short to track.
inline pfc::string8 bpm_format_mode_balance(const bpmcore::key_analysis & key)
{
	pfc::string8 out;
	if (!key.ok || key.major_fraction < 0) return out;
	if (bpm_mode_never_moves(key))
	{
		out << pfc::format_float(100.0 * key.dominant_share, 0, 0) << "% dominant ("
		    << pfc::format_float(100.0 * key.subdominant_share, 0, 0) << "% subdominant)";
		return out;
	}
	out << pfc::format_float(100.0 * key.major_fraction, 0, 0) << "% major, "
	    << key.mode_switches << (key.mode_switches == 1 ? " switch" : " switches");
	return out;
}

//! The candidates RETUNECANDIDATES lists, best first, and how many: none for
//! an offset that is not trusted, an unknown year, or one from 1976 on.
inline int bpm_retune_options(const bpmcore::key_analysis & key, int year,
                              bpmcore::retune_option (&opt)[bpmcore::key_candidate_count])
{
	if (!key.ok || !key.tuning_ok) return 0;
	return bpmcore::suggest_retune(key.tuning_cents, year, opt, bpmcore::key_candidate_count);
}

//! One candidate as RETUNE carries it and the results window's menu offers
//! it: "-1.72% to A=440".
inline pfc::string8 bpm_format_retune_option(const bpmcore::retune_option & opt)
{
	pfc::string8 out;
	out << bpm_format_signed(opt.percent, 2) << "% to " << bpmcore::retune_target_name(opt.target);
	return out;
}

//! RETUNE for the candidate the user picked in the results window, `pick`
//! being its place in RETUNECANDIDATES. Blank for no pick, which is the
//! default, or for a pick the track has no candidate at.
inline pfc::string8 bpm_format_retune(const bpmcore::key_analysis & key, int year, int pick)
{
	bpmcore::retune_option opt[bpmcore::key_candidate_count];
	const int n = bpm_retune_options(key, year, opt);
	if (pick < 0 || pick >= n) return pfc::string8();
	return bpm_format_retune_option(opt[pick]);
}

//! The pick that retunes this track to `target`: the best-ranked candidate
//! at that reference pitch, or -1 where the year does not offer it. This is
//! what choosing a pitch for several rows at once means for each of them.
inline int bpm_retune_pick_for_target(const bpmcore::key_analysis & key, int year, int target)
{
	bpmcore::retune_option opt[bpmcore::key_candidate_count];
	const int n = bpm_retune_options(key, year, opt);
	for (int i = 0; i < n; i++)
		if (opt[i].target == target) return i;
	return -1;
}

//! The reference pitch a pick retunes to, or -1 for no pick.
inline int bpm_retune_pick_target(const bpmcore::key_analysis & key, int year, int pick)
{
	bpmcore::retune_option opt[bpmcore::key_candidate_count];
	const int n = bpm_retune_options(key, year, opt);
	return (pick >= 0 && pick < n) ? opt[pick].target : -1;
}

//! The results window's Retune column: the pick, compact, or blank.
inline pfc::string8 bpm_format_retune_column(const bpmcore::key_analysis & key, int year, int pick)
{
	bpmcore::retune_option opt[bpmcore::key_candidate_count];
	const int n = bpm_retune_options(key, year, opt);
	pfc::string8 out;
	if (pick < 0 || pick >= n) return out;
	out << bpm_format_signed(opt[pick].percent, 2) << "%@" << bpmcore::retune_target_name(opt[pick].target);
	return out;
}

//! Every candidate - "-1.72%@A=440 -2.83%@A=435 +2.94%@A=435".
//!
//! There is more than one because the offset is only known modulo a semitone,
//! and because the era offers more than one reference pitch. A single
//! candidate is written on its own: this is the only retune field.
inline pfc::string8 bpm_format_retune_candidates(const bpmcore::key_analysis & key, int year)
{
	pfc::string8 out;
	bpmcore::retune_option opt[bpmcore::key_candidate_count];
	if (!key.ok || !key.tuning_ok) return out;
	const int n = bpmcore::suggest_retune(key.tuning_cents, year, opt,
	                                      bpmcore::key_candidate_count);
	for (int i = 0; i < n; i++)
	{
		if (i != 0) out << " ";
		out << bpm_format_signed(opt[i].percent, 2) << "%@"
		    << bpmcore::retune_target_name(opt[i].target);
	}
	return out;
}

//! The key column of the results window: the answer with how far to trust it.
//!
//! The confidence rides along rather than sitting in its own column because
//! the two are never read apart - "Dm" alone invites more belief than the
//! number behind it supports.
inline pfc::string8 bpm_format_key_column(const bpmcore::key_analysis & key)
{
	pfc::string8 out = bpm_format_key(key);
	if (out.is_empty()) return out;
	out << " (" << bpmcore::key_confidence_name(key.confidence) << ")";
	return out;
}

//! What the tuning column says when the pointer rests on it.
//!
//! The column has room for a number and the window has room for the column, so
//! everything that makes the number actionable has to live somewhere else:
//! which reference pitch, in which direction, by how much, and why there is
//! more than one answer. Nothing here is a new measurement - `suggest_retune`
//! ranks the same candidates that reach the RETUNE tags - it is the same
//! answer written out at the length it needs.
//!
//! Lines are separated with a bare newline. A Win32 tooltip wants CRLF and
//! this header has no business knowing that, so bpm_result_dialog converts on
//! its way out; Cocoa takes it as it is.
inline pfc::string8 bpm_format_tuning_tooltip(const bpmcore::key_analysis & key, int year)
{
	pfc::string8 out;
	if (!key.ok) return out;

	if (!key.tuning_ok)
	{
		out << "No steady pitch was found in this track, so its tuning was not "
		       "measured. A spoken introduction, a run of applause, or surface "
		       "noise on its own all look like this from here.";
		return out;
	}

	out << "Tuning is " << bpm_format_signed(key.tuning_cents, 1)
	    << " cents from A=440, and known only to within a semitone.";
	if (key.near_wrap)
		out << "\nThis one sits within 5 cents of the semitone wrap, so the key "
		       "beside it may be a semitone out.";

	enum { max_options = 4 };
	bpmcore::retune_option opt[max_options];
	const int n = bpmcore::suggest_retune(key.tuning_cents, year, opt, max_options);
	if (n < 1)
	{
		out << "\n\n";
		if (year <= 0)
			out << "This file carries no recording year, so there is no pitch to "
			       "correct towards - the offset is the same whether the side was "
			       "cut at A=435 or the transfer simply runs fast. Set ORIGINALDATE "
			       "or DATE and scan it again.";
		else
			out << "Recorded " << year << ", by which time sides were cut at A=440 "
			       "alone, so an offset this size belongs to the transfer rather "
			       "than to a pitch standard.";
		return out;
	}

	out << "\n";
	for (int i = 0; i < n; i++)
		out << "\n    " << bpm_format_signed(opt[i].percent, 2) << "%  to "
		    << bpmcore::retune_target_name(opt[i].target);

	out << "\n\nA plus means play it faster.";
	if (n > 1)
	{
		// Why there is more than one, and no more history than the era table
		// actually carries. "Both were in use in 1935" would be wrong - they
		// were not, and A=440 is on the list because the prior leaves it a
		// quarter rather than because anyone used it. That both are in range,
		// and that the order is the year's opinion, is true of every year.
		bool wrapped = false, both_pitches = false;
		for (int i = 0; i < n; i++)
			for (int j = i + 1; j < n; j++)
			{
				if (opt[i].target == opt[j].target) wrapped = true;
				else both_pitches = true;
			}
		out << " More than one fits the same measurement";
		if (wrapped) out << ": the offset cannot tell a semitone apart";
		if (wrapped && both_pitches) out << ", and ";
		else if (both_pitches) out << ": ";
		if (both_pitches) out << "more than one reference pitch is in range for " << year;
		out << ". They are in the order that year makes likely.";
	}
	return out;
}

//! What the pointer resting anywhere on a row of results says.
//!
//! The whole row rather than the tuning cell alone, because a report-mode list
//! view offers its tooltip by item and not by cell: hovering a column on the
//! right of the row produced nothing at all, which is exactly what the tuning
//! column is, and is why the first attempt at this never appeared.
//!
//! `clipped` says the title column is drawing the title cut short. A title
//! with nothing to follow it is worth repeating only then - otherwise the
//! tooltip would say back what is already on screen, on every row, forever.
inline pfc::string8 bpm_format_row_tooltip(const char * title, bool clipped,
                                           const bpmcore::key_analysis & key, int year)
{
	const pfc::string8 tuning = bpm_format_tuning_tooltip(key, year);
	pfc::string8 out;
	if (tuning.is_empty() && !clipped) return out;
	if (title != NULL && *title != '\0')
	{
		out << title;
		if (!tuning.is_empty()) out << "\n\n";
	}
	out << tuning;
	return out;
}

//! The tuning column: cents, and a mark where the value is not to be trusted.
inline pfc::string8 bpm_format_tuning_column(const bpmcore::key_analysis & key)
{
	pfc::string8 out;
	if (!key.ok) return out;
	if (!key.tuning_ok) { out << "?"; return out; }
	out << bpm_format_signed(key.tuning_cents, 1) << " c";
	// Within 5 cents of the wrap the pitch-class binning becomes unstable and
	// the key can land a semitone out, so say so where it can be seen.
	if (key.near_wrap) out << " (!)";
	return out;
}

#endif // __BPM_KEY_FORMAT_H__
