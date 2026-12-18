#include "Screens.h"

#include <Arduino.h>

#include "Presets.h"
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
const char *const HELP_PURGE = "Court : une goutte. Long : ouverte. 2 clics : vidange. 3 clics : amorcage. Encodeur : retour.";

std::atomic<int> currentPage{0};
std::atomic<int> selectedField{1};

std::atomic<bool> presetsRequested{false};
std::atomic<bool> presetsClosed{false};
std::atomic<int> loadedPreset{-1};

static const char *const HELP_PRESETS_LOAD = "Touchez un prereglage pour le charger. T taille, N gouttes, I intervalle, D delai.";
static const char *const HELP_PRESETS_SAVE = "Touchez un emplacement pour y enregistrer les reglages actuels.";
// Written and read from loop() only.
static bool presetsSaveMode = false;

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

static void showPresetsMode()
{
  nextion::setText("mode", presetsSaveMode ? "Mode : Enregistrer" : "Mode : Charger");
  helpText.setText(presetsSaveMode ? HELP_PRESETS_SAVE : HELP_PRESETS_LOAD);
}

static void showSlot(int slot)
{
  char object[4];
  char text[40];
  snprintf(object, sizeof(object), "b%d", slot);
  describePreset(slot, text, sizeof(text));
  nextion::setText(object, text);
}

void showPresetsPage()
{
  nextion::sendCommand("page 4");
  currentPage = PRESETS_PAGE;
  presetsSaveMode = false;
  for (int slot = 0; slot < PRESET_COUNT; slot++)
  {
    showSlot(slot);
  }
  showPresetsMode();
}

static void onPresetsTouch(uint8_t component)
{
  if (component == MODE_BUTTON)
  {
    presetsSaveMode = !presetsSaveMode;
    showPresetsMode();
    return;
  }
  if (component == BACK_BUTTON)
  {
    presetsClosed = true;
    return;
  }
  int slot = component - FIRST_SLOT_BUTTON;
  if (slot < 0 || slot >= PRESET_COUNT)
  {
    return;
  }
  char text[64];
  if (presetsSaveMode)
  {
    savePreset(slot);
    showSlot(slot);
    // Back to load mode, so that a second touch does not overwrite another slot.
    presetsSaveMode = false;
    nextion::setText("mode", "Mode : Charger");
    snprintf(text, sizeof(text), "Reglages enregistres dans le prereglage %d.", slot + 1);
    helpText.setText(text);
  }
  else if (loadPreset(slot))
  {
    loadedPreset = slot;
    presetsClosed = true;
  }
  else
  {
    snprintf(text, sizeof(text), "Le prereglage %d est vide.", slot + 1);
    helpText.setText(text);
  }
}

void onDisplayTouch(uint8_t page, uint8_t component, bool pressed)
{
  // React on release only.
  if (pressed)
  {
    return;
  }
  if (page == PRESETS_PAGE && currentPage == PRESETS_PAGE)
  {
    onPresetsTouch(component);
    return;
  }
  if (page != CONFIGURE_PAGE)
  {
    return;
  }
  if (component == PRESETS_BUTTON)
  {
    presetsRequested = true;
    return;
  }
  if (findField(component) == nullptr)
  {
    return;
  }
  ESP_LOGD(TAG, "Selection %d -> %d", selectedField.load(), component);
  // Touching a field gives the encoder back to the fields.
  sweepStopEditing();
  selectField(selectedField, component);
}
