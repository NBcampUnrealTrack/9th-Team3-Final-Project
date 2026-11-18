"""Summarize recorded PIE evidence, without treating a miss as a successful counter.

Usage: python summarize_breath_triple.py path/to/results.json
Damage after the first follow-up completes is reported separately.
"""
import json
import sys

HEALTH = ['Health', 'HeadHealth', 'TorsoHealth', 'ArmsHealth', 'LegsHealth']


def summarize(case):
    samples = case['samples']
    volleys = []
    for shot in case['shots']:
        if not volleys or shot['t'] - volleys[-1] > .1:
            volleys.append(shot['t'])
    last = volleys[2] if len(volleys) >= 3 else None
    recovery_end = None
    for sample in samples:
        if last is not None and sample['t'] > last + .2 and sample['montage'] != 'AM_Heukgwan_BreathTriple_Recovery':
            recovery_end = sample['t']
            break
    part = 'Monster.Part.Heukgwan.' + ('Head' if case['aim'] == 'head' else 'ForelegR')
    initial = samples[0]['parts'].get(part, 0)
    hit = next((s['t'] for s in samples if s['parts'].get(part, 0) > initial), None)
    follow = next((s for s in samples if recovery_end is not None and s['t'] >= recovery_end and s['active']), None)
    follow_end = None
    if follow:
        follow_end = next((s['t'] for s in samples if s['t'] > follow['t'] and follow['active'][0] not in s['active']), samples[-1]['t'])
    damage = []
    for before, after in zip(samples, samples[1:]):
        losses = {k: round(before['vitals'][k] - after['vitals'][k], 3) for k in HEALTH if before['vitals'][k] - after['vitals'][k] > .01}
        if losses:
            damage.append({'t': after['t'], 'loss': losses})
    exit_time = next((r['t'] for r in case['responses'] if r.get('kind') == 'counter_exit' and r['ok']), None)
    counter_sample = next((s for s in samples if hit is not None and s['t'] >= hit), None)
    before_follow = [s['vitals']['BoostGauge'] for s in samples if hit is not None and follow is not None and hit <= s['t'] <= follow['t']]
    through_follow = [s['vitals']['BoostGauge'] for s in samples if hit is not None and follow_end is not None and hit <= s['t'] <= follow_end + .2]
    return {
        'distance_m': case['distance'], 'enraged': case['rage'], 'aim': case['aim'],
        'volleys_s': volleys[:3], 'recovery_end_s': recovery_end,
        'recovery_duration_s': round(recovery_end - last, 3) if recovery_end and last else None,
        'counter_hit_s': hit, 'counter_before_recovery_end': hit is not None and recovery_end is not None and last < hit < recovery_end,
        'exit_roll_s': exit_time,
        'exit_margin_s': round(recovery_end - exit_time, 3) if recovery_end and exit_time else None,
        'followup': follow['active'][0] if follow else None,
        'followup_start_s': follow['t'] if follow else None, 'followup_end_s': follow_end,
        'approach_damage': [d for d in damage if last is not None and d['t'] <= last],
        'recovery_damage': [d for d in damage if last is not None and recovery_end is not None and last < d['t'] <= recovery_end],
        'first_followup_damage': [d for d in damage if recovery_end is not None and follow_end is not None and recovery_end < d['t'] <= follow_end + .2],
        'later_damage': [d for d in damage if follow_end is not None and d['t'] > follow_end + .2],
        'accepted_rolls': [r['t'] for r in case['rolls'] if r['ok']],
        'ai_resumed': case.get('ai_resumed', False),
        'energy_at_counter_hit': counter_sample['vitals']['BoostGauge'] if counter_sample else None,
        'minimum_energy_counter_to_followup': min(before_follow) if before_follow else None,
        'energy_at_followup_start': follow['vitals']['BoostGauge'] if follow else None,
        'minimum_energy_through_followup': min(through_follow) if through_follow else None,
    }


if __name__ == '__main__':
    with open(sys.argv[1], encoding='utf8') as source:
        cases = json.load(source)
    print(json.dumps([summarize(c) for c in cases], ensure_ascii=False, indent=2))
