/**
 * VR Conveyor Trainer - Quest playtest feedback form.
 *
 * How to use (about 2 minutes):
 *   1. Go to https://script.google.com and click "New project".
 *   2. Delete the sample code, paste this whole file in, and click Save.
 *   3. Pick "createFeedbackForm" in the function dropdown and click Run.
 *   4. Allow the permissions Google asks for (it only creates a form and a sheet in your Drive).
 *   5. Open "Execution log": it prints the link to share with testers and the link to edit the form.
 * Responses are collected in a new Google Sheet named "VR Conveyor Trainer - Playtest Responses".
 */
function createFeedbackForm() {
  var form = FormApp.create('VR Conveyor Trainer - Playtest Feedback');
  form.setDescription(
    'Thanks for testing the VR Conveyor Maintenance Trainer (Project 02).\n' +
    'Please fill this in right after your run. It takes about 3 minutes.\n\n' +
    'Training simulation only: not a real lockout/tagout procedure or safety certification.');
  form.setProgressBar(true);
  form.setCollectEmail(false);
  form.setConfirmationMessage('Thanks! Your feedback helps us get this ready for the showcase.');

  // ---------------------------------------------------------------- about you
  form.addSectionHeaderItem().setTitle('About you and your setup');
  form.addTextItem().setTitle('Your name (optional)');
  form.addMultipleChoiceItem().setTitle('Headset used')
    .setChoiceValues(['Quest 2', 'Quest 3', 'Quest 3S', 'Quest Pro', 'Desktop (no headset)'])
    .showOtherOption(true).setRequired(true);
  form.addMultipleChoiceItem().setTitle('How did you interact?')
    .setChoiceValues(['Hand tracking only', 'Controllers only', 'Both hands and controllers', 'Desktop mouse and keyboard'])
    .setRequired(true);
  form.addMultipleChoiceItem().setTitle('How much VR have you used before?')
    .setChoiceValues(['Never / first time', 'A few times', 'Regularly']).setRequired(true);

  // ---------------------------------------------------------------- your run
  form.addPageBreakItem().setTitle('Your run');
  form.addTextItem().setTitle('Your time from the playtest board (e.g. 2:45)')
    .setHelpText('Shown as "Time" on the Playtest board, and in Saved/Playtest/playtest_runs.csv.');
  form.addMultipleChoiceItem().setTitle('Did you finish without help from someone else?')
    .setChoiceValues(['Yes, on my own', 'Yes, but I needed a hint', 'No, I got stuck']).setRequired(true);
  form.addMultipleChoiceItem().setTitle('Which part was faulty in your round?')
    .setChoiceValues(['Belt (torn edge)', 'Idler roller (cracked / out of line)', 'Motor housing (oil leak)', 'Not sure'])
    .setRequired(true);
  form.addMultipleChoiceItem().setTitle('Did you pick the right faulty part on the first try?')
    .setChoiceValues(['Yes', 'No, it took more tries']).setRequired(true);
  form.addCheckboxItem().setTitle('Which steps were confusing or slow? (tick any)')
    .setChoiceValues([
      'Welcome / pressing START',
      'Reading the work order',
      'Stop machine / isolate power checklist',
      'Finding the 3 tagged parts',
      'Inspecting for the fault',
      'Choosing the faulty part',
      'Choosing what to do next',
      'None - all clear'
    ]);

  // ---------------------------------------------------------------- interaction (poke only)
  form.addPageBreakItem().setTitle('Touching things (poke)')
    .setHelpText('1 = very poor, 5 = excellent');
  scale_(form, 'Pressing buttons on the control box worked reliably');
  scale_(form, 'Touching conveyor parts (belt, roller, motor) worked reliably');
  scale_(form, 'It was clear when something was about to be touched (it lit up)');
  form.addMultipleChoiceItem().setTitle('Reaching down to the rollers felt...')
    .setChoiceValues(['Comfortable', 'A bit awkward', 'Uncomfortable / too low', 'I did not need to reach them']);
  form.addParagraphTextItem().setTitle('Any missed presses or accidental presses? What happened?');

  // ---------------------------------------------------------------- clarity
  form.addPageBreakItem().setTitle('Instructions and text')
    .setHelpText('1 = strongly disagree, 5 = strongly agree');
  scale_(form, 'The instruction board always told me what to do next');
  scale_(form, 'The work order clipboard was easy to read');
  form.addMultipleChoiceItem().setTitle('Text size in the headset was...')
    .setChoiceValues(['Too small', 'About right', 'Too big']);
  form.addMultipleChoiceItem().setTitle('Did you understand this is a training simulation, not a real safety procedure?')
    .setChoiceValues(['Yes', 'No', 'Not sure']).setRequired(true);

  // ---------------------------------------------------------------- comfort and performance
  form.addPageBreakItem().setTitle('Comfort and performance');
  form.addMultipleChoiceItem().setTitle('Any motion sickness or discomfort?')
    .setChoiceValues(['None', 'Slight', 'Moderate', 'Strong - had to stop']).setRequired(true);
  form.addScaleItem().setTitle('How smooth did it run? (frame rate)')
    .setBounds(1, 5).setLabels('Very choppy', 'Perfectly smooth');
  form.addCheckboxItem().setTitle('Did you notice any of these? (tick any)')
    .setChoiceValues([
      'Flickering or flashing',
      'Stutter / freezing when turning my head',
      'Text hard to read or blurry',
      'Objects floating or in the wrong place',
      'Hands or controllers not tracking',
      'None'
    ]).showOtherOption(true);

  // ---------------------------------------------------------------- overall
  form.addPageBreakItem().setTitle('Overall');
  form.addScaleItem().setTitle('How much does it feel like a real factory?')
    .setBounds(1, 5).setLabels('Not at all', 'Very real');
  form.addScaleItem().setTitle('Would this help a new technician learn conveyor parts and fault reporting?')
    .setBounds(1, 5).setLabels('Not at all', 'Very much').setRequired(true);
  form.addParagraphTextItem().setTitle('Best thing about it');
  form.addParagraphTextItem().setTitle('One thing we should fix first');
  form.addParagraphTextItem().setTitle('Anything else?');

  // Collect responses in a new Sheet.
  var sheet = SpreadsheetApp.create('VR Conveyor Trainer - Playtest Responses');
  form.setDestination(FormApp.DestinationType.SPREADSHEET, sheet.getId());

  Logger.log('Share with testers: ' + form.getPublishedUrl());
  Logger.log('Edit the form:      ' + form.getEditUrl());
  Logger.log('Responses sheet:    ' + sheet.getUrl());
}

/** 1-5 agreement scale. */
function scale_(form, title) {
  return form.addScaleItem().setTitle(title).setBounds(1, 5).setLabels('Poor', 'Excellent');
}
