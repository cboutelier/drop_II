#include "Screens.h"

#include <Arduino.h>

#include "Settings.h"
#include "Sweep.h"

static const char *TAG = "drop";

const nextion::Number delayFirstDropField("delay_ms");
const nextion::Number countDownField("countdown");
const nextion::Number dropSizeField("drop_size");
const nextion::Number dropCountField("drops_count");
const nextion::Number intervalField("interval");

const nextion::Number runningCountDownField("coundown_v");

// 2 lines of about 50 characters. No accents: the font may not have them.
const nextion::Text helpText("help");
static const char *const HELP_NO_FIELD = "Touchez un champ pour le regler avec l'encodeur.";
const char *const HELP_PURGE = "Appui long : vanne ouverte. Appui court : une goutte. Tourner l'encodeur : retour.";

std::atomic<int> currentPage{0};
std::atomic<int> selectedField{1};

// A field is highlighted by cropping its background from another picture
// (picc): 0 is the plain dashboard, each field has its "selected" variant.
struct Field
{
  int id;
  const char *name;
  int selectedPicture;
  const char *help;
};

static const Field FIELDS[] = {
    {DELAY_FIELD, "delay_ms", 1, "Temps entre la fin de la 1re goutte et le flash. Plus long : la scene est saisie plus tard."},
    {COUNTDOWN_FIELD, "countdown", 2, "Secondes avant le tir. L'appareil s'ouvre 1 s avant la premiere goutte."},
    {DROPCOUNT_FIELD, "drops_count", 3, "Gouttes lachees a chaque tir. 2 ou plus pour obtenir des collisions."},
    {DROPSIZE_FIELD, "drop_size", 4, "Temps d'ouverture de la vanne pour chaque goutte. Plus long : goutte plus grosse."},
    {INTERVAL_FIELD, "interval", 5, "Vanne fermee entre deux gouttes. Regle le moment, donc la hauteur, de la collision."},
};

static const Field *findField(int id)
{
  for (const Field &field : FIELDS)
  {
    if (field.id == id)
    {
      return &field;
    }
  }
  return nullptr;
}

static void selectField(int previousSelected, int selected)
{
  char command[32];
  const Field *previous = findField(previousSelected);
  if (previous != nullptr)
  {
    snprintf(command, sizeof(command), "%s.picc=0", previous->name);
    nextion::sendCommand(command);
  }
  const Field *next = findField(selected);
  if (next != nullptr)
  {
    snprintf(command, sizeof(command), "%s.picc=%d", next->name, next->selectedPicture);
    nextion::sendCommand(command);
  }
  ESP_LOGD(TAG, "Selected: %d", selected);
  selectedField = selected;
  showHelp();
}

void showHelp()
{
  if (sweepActive)
  {
    char text[128];
    sweepDescribe(text, sizeof(text));
    helpText.setText(text);
    return;
  }
  const Field *field = findField(selectedField);
  helpText.setText(field != nullptr ? field->help : HELP_NO_FIELD);
}

static void initConfigurePage()
{
  delayFirstDropField.setValue(delayFirstDrop);
  countDownField.setValue(countDownStart);
  dropSizeField.setValue(dropSize);
  dropCountField.setValue(dropCount);
  intervalField.setValue(interval);
}

void showConfigurePage()
{
  nextion::sendCommand("page 1");
  initConfigurePage();
  // Loading the page resets the highlight: show the selection and its help again.
  selectField(0, selectedField);
  currentPage = CONFIGURE_PAGE;
}

void onDisplayTouch(uint8_t page, uint8_t component, bool pressed)
{
  // React on release, on the configure page only.
  if (pressed || page != CONFIGURE_PAGE || findField(component) == nullptr)
  {
    return;
  }
  ESP_LOGD(TAG, "Selection %d -> %d", selectedField.load(), component);
  // Touching a field gives the encoder back to the fields.
  sweepStopEditing();
  selectField(selectedField, component);
}
