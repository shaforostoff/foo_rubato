#include "stdafx.h"

#include "file_info_filter_bpm.h"

#include "bpm_result_format.h"
#include "bpm_tag_fields.h"
#include "format_bpm.h"
#include "globals.h"
#include "version.h"

file_info_filter_bpm::file_info_filter_bpm(const metadb_handle_list & p_tracks,
                                           const char * p_bpm_tag,
                                           const std::vector<bpm_track_result> & p_results,
                                           const char * p_rhythm_tag)
	: m_bpm_tag(p_bpm_tag), m_rhythm_tag(p_rhythm_tag != nullptr ? p_rhythm_tag : "")
	, m_from_analysis(true)
	, m_write_initial(bpm_config_write_initial_bpm)
	, m_write_algorithm(bpm_config_write_bpm_algorithm)
	, m_write_fbpm(bpm_config_write_fbpm)
	, m_write_meter(bpm_config_write_meter)
	, m_write_key(bpm_config_write_key)
	, m_write_key_candidates(bpm_config_write_key_candidates)
	, m_write_key_pair(bpm_config_write_key_pair)
	, m_write_tuning(bpm_config_write_tuning)
	, m_write_retune(bpm_config_write_retune)
{
	pfc::dynamic_assert(p_tracks.get_count() == p_results.size());
	pfc::array_t<t_size> order;
	order.set_size(p_tracks.get_count());
	order_helper::g_fill(order.get_ptr(), order.get_size());
	p_tracks.sort_get_permutation_t(pfc::compare_t<metadb_handle_ptr, metadb_handle_ptr>, order.get_ptr());

	// The tracks are sorted so apply_filter can bsearch them, and the results
	// follow the same permutation. One array to keep in step rather than six,
	// which is what the result struct is for.
	m_tracks.set_count(order.get_size());
	m_results.resize(order.get_size());
	for (t_size n = 0; n < order.get_size(); n++)
	{
		m_tracks[n] = p_tracks[order[n]];
		m_results[n] = p_results[order[n]];
	}
}

file_info_filter_bpm::file_info_filter_bpm(metadb_handle_ptr p_track, const char * p_bpm_tag, double p_bpm_result)
	: m_bpm_tag(p_bpm_tag)
	, m_from_analysis(false)
	, m_write_initial(bpm_config_write_initial_bpm)
	, m_write_algorithm(bpm_config_write_bpm_algorithm)
	, m_write_fbpm(bpm_config_write_fbpm)
	, m_write_meter(false)
	, m_write_key(false)
	, m_write_key_candidates(false)
	, m_write_key_pair(false)
	, m_write_tuning(false)
	, m_write_retune(false)
{
	m_tracks.add_item(p_track);
	m_results.resize(1);
	m_results[0].bpm = p_bpm_result;
}

void file_info_filter_bpm::set_or_remove(file_info & p_info, const char * field,
                                         const pfc::string8 & value, bool enabled)
{
	if (value.is_empty() || !enabled) p_info.meta_remove_field(field);
	else p_info.meta_set(field, value);
}

bool file_info_filter_bpm::apply_filter(metadb_handle_ptr p_track, t_filestats p_stats, file_info & p_info)
{
	t_size index;
	if (!m_tracks.bsearch_t(pfc::compare_t<metadb_handle_ptr, metadb_handle_ptr>, p_track, index))
		return false;

	const bpm_track_result & r = m_results[index];

	// A tempo the grid never settled on - or a tap with no interval in it yet
	// - leaves the BPM fields as they were. Writing it would put a 0 over a
	// hand tap, with an attribution vouching for the 0. The key and tuning
	// below stand on their own, as in the DeaDBeeF plugin.
	if (r.bpm > 0)
	{
		format_bpm bpm_value(r.bpm);
		p_info.meta_set(m_bpm_tag, bpm_value);

		// The same tempo unrounded, for a hand tap as much as for an analysis:
		// it is the BPM tag's value, only without the rounding. Removed when
		// switched off, like INITIALBPM, rather than left describing an
		// earlier BPM.
		const pfc::string8 fbpm = format_bpm(r.bpm, BPM_PRECISION_2DP).get_ptr();
		set_or_remove(p_info, BPM_FBPM_TAG, fbpm, m_write_fbpm);

		// Record what produced the number, or clear an attribution that is no
		// longer true. Only a BPM the analysis stands behind is stamped: for one
		// tapped by hand, or doubled or halved by the user, an attribution left
		// over from an earlier scan would be claiming credit for a number the
		// analysis did not produce.
		//
		// The clearing is not the preferences page's to switch off. Turning the
		// attribution off means this component stops adding one, not that it
		// starts leaving behind a claim it knows to be false - which is the whole
		// value of the field, its presence being what marks a BPM as measured
		// rather than tapped.
		const bool ours = m_from_analysis && !r.adjusted;
		if (!ours) p_info.meta_remove_field(BPM_ALGORITHM_TAG);
		else if (m_write_algorithm) p_info.meta_set(BPM_ALGORITHM_TAG, FOO_RUBATO_ALGORITHM);

		// The tempo the track opens at, which on a side that eases off for the
		// singer is several BPM above the figure for the whole of it.
		pfc::string8 initial;
		if (m_from_analysis && r.initial_bpm > 0) initial = format_bpm(r.initial_bpm);
		set_or_remove(p_info, BPM_INITIAL_TAG, initial, m_write_initial);
	}

	if (!m_rhythm_tag.is_empty() && !r.rhythm.is_empty())
		p_info.meta_set(m_rhythm_tag, r.rhythm);

	// A hand tap says nothing about the key or the tuning, so it leaves both
	// alone rather than clearing measurements that are still true. Everything
	// below this line is for an analysis result only.
	if (!m_from_analysis) return true;

	// The detected dance as the genre, where the file has none. Written
	// regardless of the rhythm tag above, which stays switched off: GENRE is
	// a field every player shows, and an empty one tells nobody anything.
	if (const char * genre = bpm_genre_to_write(p_info.meta_get(BPM_GENRE_TAG, 0), r.rhythm,
	                                            r.rhythm_confidence,
	                                            bpmcore::rhythm_name(bpmcore::rhythm_other)))
		p_info.meta_set(BPM_GENRE_TAG, genre);

	// The time signature, from the genre the file now has - the one just
	// written, or the one already there, which is somebody's own call and
	// outranks the classifier. Any other genre, or none, leaves METER alone:
	// it is not a field this component owns.
	if (m_write_meter)
		if (const char * meter = bpm_meter_for_genre(p_info.meta_get(BPM_GENRE_TAG, 0)))
			p_info.meta_set(BPM_METER_TAG, meter);

	// How far to trust the key, beside it. The key on its own reads as a
	// fact; it is right 79% of the time, and KEYCONFIDENCE, which says so,
	// travels with it. KEYCANDIDATES and KEYS have their own switches, and
	// like every other field are removed rather than left stale when off.
	const pfc::string8 key_name = bpm_format_key(r.key);
	set_or_remove(p_info, BPM_KEY_CANDIDATES_TAG,
	              bpm_format_key_candidates(r.key), m_write_key && m_write_key_candidates);
	set_or_remove(p_info, BPM_KEY_PAIR_TAG,
	              bpm_format_key_pair(r.key), m_write_key && m_write_key_pair);
	set_or_remove(p_info, BPM_KEY_CONFIDENCE_TAG,
	              bpm_format_key_confidence(r.key), m_write_key);
	set_or_remove(p_info, BPM_MODE_BALANCE_TAG,
	              bpm_format_mode_balance(r.key), m_write_key);

	// The key itself, written once, to the container's standard slot - TKEY,
	// "initialkey" or INITIALKEY - which is where players and DJ tools look.
	//
	// Earlier versions also wrote a plain KEY beside it. That is no longer
	// written, and one already on the file is left exactly as it is: it may
	// be another tagger's (Picard writes KEY in a Vorbis comment), and nothing
	// on the file says whose it is.

	// The slot is shared: beaTunes keeps its own key there, with its own
	// KeyAlgorithm beside it. Writing ours over it is the point. Clearing it
	// is not ours to do unless we put it there, so when this scan writes no
	// key the slot and the attribution go only if the attribution names this
	// component. A slot with no attribution beside it is left alone: no
	// earlier version wrote the slot, so whoever did was someone else - Mixed
	// In Key writes TKEY with no attribution at all.
	const bool key_ours = m_write_key && !key_name.is_empty();
	const char * const key_slot = bpm_initial_key_field(p_track->get_path());
	const bpm_attribution key_was = bpm_attribution_of(
		p_info.meta_get(BPM_KEY_ALGORITHM_TAG, 0), FOO_RUBATO_ALGORITHM_NAME);
	if (key_ours)
	{
		p_info.meta_set(key_slot, key_name);
		// Stamped if the attribution is switched on, and otherwise removed
		// whoever wrote it: an older one would now describe our key.
		if (m_write_algorithm) p_info.meta_set(BPM_KEY_ALGORITHM_TAG, FOO_RUBATO_ALGORITHM);
		else p_info.meta_remove_field(BPM_KEY_ALGORITHM_TAG);
	}
	else if (key_was == bpm_attribution_ours)
	{
		p_info.meta_remove_field(key_slot);
		p_info.meta_remove_field(BPM_KEY_ALGORITHM_TAG);
	}

	// Tuning, on the same terms. TUNING is also beaTunes' field, so ours
	// replaces theirs, and TuningAlgorithm has to follow or the file credits
	// beaTunes for our number. Nothing is cleared that another tagger wrote;
	// a TUNING with no attribution is cleared as before, because that is
	// what every earlier version of this component wrote.
	const pfc::string8 tuning = bpm_format_tuning(r.key);
	const bpm_attribution tuning_was = bpm_attribution_of(
		p_info.meta_get(BPM_TUNING_ALGORITHM_TAG, 0), FOO_RUBATO_ALGORITHM_NAME);
	if (m_write_tuning && !tuning.is_empty())
	{
		p_info.meta_set(BPM_TUNING_TAG, tuning);
		if (m_write_algorithm) p_info.meta_set(BPM_TUNING_ALGORITHM_TAG, FOO_RUBATO_ALGORITHM);
		else p_info.meta_remove_field(BPM_TUNING_ALGORITHM_TAG);
	}
	else if (tuning_was != bpm_attribution_foreign)
	{
		p_info.meta_remove_field(BPM_TUNING_TAG);
		p_info.meta_remove_field(BPM_TUNING_ALGORITHM_TAG);
	}

	// RETUNE is the one correction the user picked from the list in the
	// results window, and is written only then - whatever the switch for the
	// list says, the pick being a request of its own. With no pick a RETUNE
	// already on the file is left as it is: it may be an earlier pick, and a
	// rescan is no reason to undo one.
	const pfc::string8 retune = bpm_format_retune(r.key, r.year, r.retune_pick);
	if (!retune.is_empty()) p_info.meta_set(BPM_RETUNE_TAG, retune);

	// The speed corrections, every one the era offers, best first.
	set_or_remove(p_info, BPM_RETUNE_CANDIDATES_TAG,
	              bpm_format_retune_candidates(r.key, r.year), m_write_retune);

	return true;
}
