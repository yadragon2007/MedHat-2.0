// Use cases for the case studies page (/cases): what each heart mode is for,
// and what to try on the model. Keyed by MODES id (modes.js).
// Educational simulation, not clinical advice.

export const GENERAL_USE_CASES = [
  {
    title: "Teach ECG reading",
    text: "Show a normal rhythm next to three conduction problems on the same paper scale (25 mm/s, 10 mm/mV), so students can compare P waves, PR intervals and dropped beats.",
  },
  {
    title: "Show why a pacemaker is needed",
    text: "Each disease mode starts with the untreated rhythm on the heart model and the ECG, so the pauses, blocked beats or slow ventricle are easy to see and feel.",
  },
  {
    title: "Show how a pacemaker decides",
    text: "The pulses graph sits under the ECG on the same time axis. Every atrial or ventricular pulse MedHat fires lines up with the beat it treats, next to what it sensed.",
  },
  {
    title: "Link the body to the pacing rate",
    text: "The temperature, blood pressure and sweat pots act as exercise, fever and low blood pressure. In modes 1 and 3 the pacing rate rises with them (rate response).",
  },
  {
    title: "Replay a real published case",
    text: "Modes 1 to 3 copy a real patient report: the same findings, pacemaker settings and, for modes 2 and 3, the same strange-looking beats that turned out to be normal device behaviour.",
  },
];

export const CASE_USE_CASES = {
  0: {
    summary: "The healthy reference rhythm. MedHat only listens and never paces.",
    useCases: [
      "Start every session here, so the audience knows what a normal P-QRS-T looks like before seeing a disease.",
      "Check the setup: the ECG baseline should sit on 0 mV and the BPM on the monitor should follow the pot on the Human ESP32.",
      "Compare against any other mode: switch back here to show what has changed.",
    ],
    tryIt: [
      "Press Normal on the website (or button 1 on the Human ESP32).",
      "Turn the BPM pot: the rate follows from 60 to 100 bpm and the servos speed up.",
      "Look at the pulses graph: it stays empty, because a healthy heart needs no pacing.",
    ],
  },
  1: {
    summary: "The sinus node stops for seconds at a time. A dual chamber pacemaker fills the pauses and adds rate response.",
    useCases: [
      "Teach sick sinus syndrome: slow sinus beats, then a flat line with no P and no QRS (sinus arrest), the cause of the patient's fainting.",
      "Show atrial pacing (AAI): MedHat paces only when no P wave comes in time, so every pause is filled with an atrial pulse.",
      "Show rate response: his own sinus node cannot speed up, so MedHat raises the pacing rate with sweat, fever and low blood pressure (60 up to 120 bpm).",
      "Show the AAI to DDD switch: if atrial beats stop reaching the ventricle, MedHat starts pacing the ventricle too.",
    ],
    tryIt: [
      "Press Mode 1 and wait for a pause on the ECG: a blue atrial pulse appears where the beat was missing.",
      "Raise the sweat or temperature pot: the sensor rate and the pacing rate climb on the rate response card.",
      "Lower the blood pressure pot below 110 mmHg: it also raises the rate, and below 90 mmHg the alarm turns on.",
    ],
  },
  2: {
    summary: "Some P waves suddenly fail to reach the ventricle, with no warning. A DDD pacemaker paces the ventricle after every P wave.",
    useCases: [
      "Teach Mobitz type II: a fixed PR on every conducted beat, then a P wave with no QRS. Compare it with Wenckebach, where the PR grows first.",
      "Show that the block worsens with demand: 4:3 at rest, 3:2, then 2:1 when sweat, fever or low blood pressure push his sinus rate up.",
      "Show DDD tracking: the ventricle follows his own atrial rate up to 120 bpm, so blocked beats no longer slow the heart.",
      "Compare the case's settings (every beat paced at 150 ms) with the blocked-beats-only option, where conducted beats stay narrow.",
      "Explain pseudo-fusion: with VIP on, 3 beats every 30 s show a spike on his own QRS. It looks like a fault but is normal device behaviour.",
    ],
    tryIt: [
      "Press Mode 2 and find a P wave with no QRS after it on the ECG.",
      "Switch between Case settings and Blocked beats only on the DDD card under the vitals, and watch the orange ventricular pulses change.",
      "Turn VIP on and wait up to 30 s for the three pseudo-fusion beats.",
      "Raise the sweat pot: the atrial rate climbs and the paced ventricle follows.",
    ],
  },
  3: {
    summary: "No signal reaches the ventricle at all. Atria and ventricles beat on their own. A DDDR pacemaker pairs them again.",
    useCases: [
      "Teach complete heart block: P waves and QRS complexes each keep their own rate, so the PR changes on every beat (AV dissociation).",
      "Explain pseudofusion and safety pacing with the real case: at lower rate 60 the spikes land on her own QRS and look like a malfunction.",
      "Show how the doctors fixed it: raising the lower rate to 65 takes over the rhythm and gives clean A-V sequential pacing.",
      "Switch the pacemaker off to show the untreated block, then on again to show what it changes.",
      "Show DDDR rate response: sweat, fever and low blood pressure raise both her sinus rate and the pacing rate.",
    ],
    tryIt: [
      "Press Mode 3 and compare the P waves with the QRS complexes: they do not line up.",
      "On the DDDR card, pick Case: lower rate 60 and look for spikes right on her narrow QRS.",
      "Pick Case fix: lower rate 65: every beat becomes an atrial pulse, then a ventricular pulse 180 ms later.",
      "Turn safety pacing off, then switch the pacemaker off, and compare the ECG each time.",
    ],
  },
};
