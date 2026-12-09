// KOCH prologue dialogue, played as subtitles by UKochInkDialogue (Source/KochSimulator/Narrative).
// A knot named after a story event plays on that event ("Gate.Refused" -> gate_refused); UKochAnnouncerSubsystem plays
// the PA and radio knots below on alert changes. The gate guard's own lines live in AKochGateEncounter (R3), so there
// are no gate_* knots here (they would double the subtitles).
// Tags per line: #speaker:NAME, #dur:SECONDS (else reading time), #event:Story.Event (fired when the line shows),
// #pre:<sound> (plays first, e.g. pa_chime / radio_on), #sfx:<sound> (plays with the line),
// #voice:<asset> (recorded line in /Game/KochSimulator/Audio/VO; skipped while it does not exist).
// Every line is a TODO_LORE placeholder until the lore author writes it (docs/lore/open_questions.md #4).
// Import into the editor: py "<repo>/Scripts/Unreal/story/import_ink.py"

-> DONE

// --- KOCH public address (campus speakers)

=== pa_ambient ===
{~ -> one | -> two | -> three}
= one
TODO_LORE: PA announcement, routine corporate notice. #speaker:KOCH PA #pre:pa_chime #voice:VO_PA_Ambient_01
-> DONE
= two
TODO_LORE: PA announcement, staff reminder. #speaker:KOCH PA #pre:pa_chime #voice:VO_PA_Ambient_02
-> DONE
= three
TODO_LORE: PA announcement, KOCH slogan or productivity message. #speaker:KOCH PA #pre:pa_chime #voice:VO_PA_Ambient_03
-> DONE

=== pa_alarm ===
TODO_LORE: PA alarm, intruder on the campus, staff stay inside. #speaker:KOCH PA #pre:pa_chime #voice:VO_PA_Alarm_01
-> DONE

=== pa_all_clear ===
TODO_LORE: PA all clear, back to work. #speaker:KOCH PA #pre:pa_chime #voice:VO_PA_AllClear_01
-> DONE

// --- security radio (heard through the guards' handsets)

=== radio_suspicious ===
TODO_LORE: radio, a guard reports something odd. #speaker:RADIO #pre:radio_on #voice:VO_Radio_Suspicious_01
TODO_LORE: radio, control tells him to check it out. #speaker:RADIO #voice:VO_Radio_Suspicious_02
-> DONE

=== radio_alarm ===
TODO_LORE: radio, control sends all units to the intruder. #speaker:RADIO #pre:radio_on #voice:VO_Radio_Alarm_01
-> DONE

=== radio_search ===
TODO_LORE: radio, lost him, sweep the area. #speaker:RADIO #pre:radio_on #voice:VO_Radio_Search_01
-> DONE

=== radio_gate_check ===
TODO_LORE: radio, control calls the gate guard and gets no answer. #speaker:RADIO #pre:radio_on #voice:VO_Radio_GateCheck_01
TODO_LORE: radio, control again, more worried. #speaker:RADIO #voice:VO_Radio_GateCheck_02
-> DONE
