// KOCH prologue dialogue, played as subtitles by UKochInkDialogue (Source/KochSimulator/Narrative).
// A knot named after a story event plays on that event ("Gate.Refused" -> gate_refused); UKochAnnouncerSubsystem plays
// the PA and radio knots below on alert changes. The gate guard's own lines live in AKochGateEncounter (R3), so there
// are no gate_* knots here (they would double the subtitles).
// Tags per line: #speaker:NAME, #dur:SECONDS (else reading time), #event:Story.Event (fired when the line shows),
// #pre:<sound> (plays first, e.g. pa_chime / radio_on), #sfx:<sound> (plays with the line),
// #voice:<asset> (recorded line in /Game/KochSimulator/Audio/VO; skipped while it does not exist).
// Draft lines (docs/lore/proposals/2026-12-15_full_game_draft.md) until the lore author replaces them (open_questions #4).
// Import into the editor: py "<repo>/Scripts/Unreal/story/import_ink.py"

-> DONE

// --- KOCH public address (campus speakers)

=== pa_ambient ===
{~ -> one | -> two | -> three}
= one
Good morning, KOCH. Productivity targets for this quarter are posted on every floor. #speaker:KOCH PA #pre:pa_chime #voice:VO_PA_Ambient_01
-> DONE
= two
Reminder: badges must be visible at all times. Unbadged persons will be reported. #speaker:KOCH PA #pre:pa_chime #voice:VO_PA_Ambient_02
-> DONE
= three
KOCH. Efficiency is loyalty. Loyalty is efficiency. #speaker:KOCH PA #pre:pa_chime #voice:VO_PA_Ambient_03
-> DONE

=== pa_alarm ===
Attention. Security breach on campus. All staff remain inside the buildings until further notice. #speaker:KOCH PA #pre:pa_chime #voice:VO_PA_Alarm_01
-> DONE

=== pa_all_clear ===
The situation is under control. Please return to work. #speaker:KOCH PA #pre:pa_chime #voice:VO_PA_AllClear_01
-> DONE

// --- security radio (heard through the guards' handsets)

=== radio_suspicious ===
Control, alley post. Heard something by the gate. #speaker:RADIO #pre:radio_on #voice:VO_Radio_Suspicious_01
Copy. Check it out and report. #speaker:RADIO #voice:VO_Radio_Suspicious_02
-> DONE

=== radio_alarm ===
All units, all units: armed intruder on site. Weapons free. #speaker:RADIO #pre:radio_on #voice:VO_Radio_Alarm_01
-> DONE

=== radio_search ===
We lost him. Sweep the yard, nobody leaves. #speaker:RADIO #pre:radio_on #voice:VO_Radio_Search_01
-> DONE

=== radio_gate_check ===
Gate, this is control. Gate, respond. #speaker:RADIO #pre:radio_on #voice:VO_Radio_GateCheck_01
Gate, do you copy? Somebody get eyes on the booth. #speaker:RADIO #voice:VO_Radio_GateCheck_02
-> DONE
