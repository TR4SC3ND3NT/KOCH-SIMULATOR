// KOCH prologue dialogue, played as subtitles by UKochInkDialogue (Source/KochSimulator/Narrative).
// One knot per story event: "Gate.Refused" plays gate_refused (lower case, '.' becomes '_'). Events without a knot
// play nothing. Lines run in order; choices are not supported yet.
// Tags per line: #speaker:NAME (shown above the line), #dur:SECONDS (else reading time), #event:Story.Event (fired
// when the line shows).
// Every line is a TODO_LORE placeholder until the lore author writes it (docs/lore/open_questions.md #4).
// Import into the editor: py "<repo>/Scripts/Unreal/story/import_ink.py"

-> DONE

=== gate_refused ===
TODO_LORE: the turnstile refuses entry (the hero is wearing a mask). #speaker:TURNSTILE
TODO_LORE: the guard steps out of the booth and calls the hero over. #speaker:GUARD
-> DONE

=== gate_questioning ===
TODO_LORE: the guard asks about the mask. #speaker:GUARD
TODO_LORE: the guard's second question, getting suspicious. #speaker:GUARD
-> DONE

=== gate_failed ===
TODO_LORE: the guard (or the turnstile) after a failed attempt. #speaker:GUARD
-> DONE

=== alarm_raised ===
TODO_LORE: KOCH PA alarm announcement. #speaker:KOCH PA
-> DONE
