#include <cmath>
#include <stdexcept>
#include <string>

#include "RondaEx.hpp"
#include "plugin.hpp"
#include "widgets.hpp"

using namespace rack;

struct Ronda : echodalia::EDModule
{

protected:
  /* phasors before phase offset is applied */
  double phasors[4];
  // dsp::ClockDivider debugDivider;

public:
  static const int PHASORS_LEN = 4;
  static constexpr float MAX_FREQ_BASE = 8.f;
  static constexpr float MAX_VOUT = 10.f;
  enum ParamId
  {
    RESET_PARAM,
    FREQ_PARAM,
    RATE1_PARAM,
    PHASE1_PARAM = RATE1_PARAM + PHASORS_LEN,
    // SYNC1_PARAM = PHASE1_PARAM + PHASORS_LEN,
    RUN_PARAM = PHASE1_PARAM + PHASORS_LEN,
    PARAMS_LEN
  };
  enum InputId
  {
    RUN_INPUT,
    RESET_INPUT,
    FREQ_INPUT,
    SYNC1_INPUT,
    RATE1_INPUT = SYNC1_INPUT + PHASORS_LEN,
    PHASE1_INPUT = RATE1_INPUT + PHASORS_LEN,
    INPUTS_LEN = PHASE1_INPUT + PHASORS_LEN
  };
  enum OutputId
  {
    PHSR1_OUTPUT,
    CLK1_OUTPUT = PHSR1_OUTPUT + PHASORS_LEN,
    OUTPUTS_LEN = CLK1_OUTPUT + PHASORS_LEN
  };
  enum LightId
  {
    LIGHTS_LEN
  };
  dsp::ClockDivider lightDivider;
  dsp::SchmittTrigger runTrigger;
  dsp::SchmittTrigger resetTrigger;
  dsp::SchmittTrigger syncTriggers[PHASORS_LEN];
  dsp::PulseGenerator clockPulses[PHASORS_LEN];
  bool isOutputPoly;

  float getFreqBase()
  {
    ParamQuantity* pq = getParamQuantity(FREQ_PARAM);
    if (pq) {
      return pq->getDisplayValue();
    } else {
      return 0;
    }
  }

  float getFreqCV()
  {
    return std::pow(2, getInput(FREQ_INPUT).getNormalVoltage(0.f));
  }

  float getFreqMain()
  {
    float f = getParamQuantity(FREQ_PARAM)->getDisplayValue();
    float v = getInput(FREQ_INPUT).getNormalVoltage(0.f);
    float freq = f * std::pow(2, v);
    return freq;
  }

  double getPhasor(int i, bool safe = true)
  {
    if (safe && i >= PHASORS_LEN) {
      throw std::out_of_range("out of range");
    }
    return phasors[i];
  }

  float getFreqRatio(int i)
  {
    bool is_conn;
    float ratio =
      getInputOrParamVal(RATE1_INPUT + i, RATE1_PARAM + i, is_conn, true);
    if (is_conn) {
      ratio = dsp::exp2_taylor5(math::clamp(ratio, -5.0, 5.0));
    }

    return ratio;
  }

  simd::float_4 getFreqRatio()
  {
    simd::float_4 ratio = getParamVal4(RATE1_PARAM, true);

    return ratio;
  }

  simd::float_4 getPhase()
  {
    int is_conn;
    simd::float_4 phase =
      getInputOrParamVal4(PHASE1_INPUT, PHASE1_PARAM, is_conn, true);
    return phase;
  }

  bool isRunning()
  {
    // runTrigger.process(getInput(RUN_INPUT).getNormalVoltage(1.0), 0.1, 1.0);
    runTrigger.process(getInputOrParamVal(RUN_INPUT, RUN_PARAM));
    return runTrigger.isHigh();
  }

  bool isResetting()
  {
    return resetTrigger.process(getInput(RESET_INPUT).getNormalVoltage(0) +
                                getParam(RESET_PARAM).getValue());
  }

  Ronda()
  {
    config(PARAMS_LEN, INPUTS_LEN, OUTPUTS_LEN, LIGHTS_LEN);

    configSwitch(RUN_PARAM, 0.f, 1.f, 1.0f, "Run", { "Off", "On" });
    configInput(RUN_INPUT, "Run");
    configButton(RESET_PARAM, "Sync all phasors");
    configInput(RESET_INPUT, "Sync all phasors");
    configParam(FREQ_PARAM,
                0.f,
                1.f,
                0.5f,
                "Base frequency",
                " Hz",
                MAX_FREQ_BASE + 1,
                1.f,
                -1.f);
    configInput(FREQ_INPUT, "Base frequency modifier");

    for (int i = 0; i < PHASORS_LEN; i++) {
      std::string phsr_name = "Phasor " + std::to_string(i + 1);
      configInput(i + SYNC1_INPUT, phsr_name + " sync");
      configInput(i + PHASE1_INPUT, phsr_name + " phase");
      configInput(i + RATE1_INPUT, phsr_name + " rate");
      configParam(i + PHASE1_PARAM, 0.f, 1.f, 0.f, phsr_name + " phase");
      configParam(i + RATE1_PARAM,
                  -1.f,
                  1.f,
                  0.f,
                  phsr_name + " rate",
                  "",
                  32.f,
                  1.f,
                  0.f);
      configOutput(PHSR1_OUTPUT + i, phsr_name);
      configOutput(CLK1_OUTPUT + i, phsr_name + " clock");
    }
  }

  void process(const ProcessArgs& args) override;
  // json_t* dataToJson() override;
  // void dataFromJson(json_t* root) override;
};

void
Ronda::process(const ProcessArgs& args)
{
  bool run = isRunning();
  bool reset = isResetting();
  float phsr_fl[4];
  float clk_fl[4];

  for (int i = 0; i < PHASORS_LEN; i++) {
    // NOTE: we still have to process the sync inputs on every frame, even if
    // we're ignoring the results
    bool is_sync = (syncTriggers[i].processEvent(
                      getInput(SYNC1_INPUT + i).getVoltage(), 0.1f, 1.0f) ==
                    dsp::SchmittTrigger::TRIGGERED);
    if (reset || is_sync) {
      phasors[i] = 0;
    }
    if (run) {
      if (!(phasors[i] < 0) && !(phasors[i] > 0)) {
        clockPulses[i].trigger();
      }
    }
    clk_fl[i] = (float)clockPulses[i].process(args.sampleTime) * 10.f;
    // mono clock output
    getOutput(CLK1_OUTPUT + i).setVoltage(clk_fl[i]);
    phsr_fl[i] = (float)phasors[i];
  }

  simd::float_4 phsr_simd =
    simd::fmod(simd::float_4::load(phsr_fl) + getPhase(), 1.f);

  EDModule* expander = dynamic_cast<EDModule*>(getRightExpander().module);
  bool is_expander = (expander && (expander->getModel() == modelRondaEx));
  if (is_expander) {
    int conn_mask = 0;
    simd::float_4 min_v = expander->getInputOrParamVal4(
      RondaEx::START_INPUT, RondaEx::START_PARAM, conn_mask, true);
    simd::float_4 max_v = expander->getInputOrParamVal4(
      RondaEx::END_INPUT, RondaEx::END_PARAM, conn_mask, true);
    phsr_simd *= max_v - min_v;
    phsr_simd += min_v;
    RondaExMessage* msg =
      (RondaExMessage*)expander->getLeftExpander().producerMessage;
    msg->phasor = phsr_simd;
    msg->clock = simd::float_4::load(clk_fl);
    expander->getLeftExpander().requestMessageFlip();
  } else {
    phsr_simd *= MAX_VOUT;
  }

  phsr_simd.store(phsr_fl);
  double delta = run ? (getFreqBase() * getFreqCV() * args.sampleTime) : 0;
  double ratio = 1;
  for (int i = 0; i < PHASORS_LEN; i++) {
    // mono phasor output
    getOutput(PHSR1_OUTPUT + i).setVoltage(phsr_fl[i]);

    // advance the phasor
    ratio = (double)getFreqRatio(i);
    phasors[i] += delta * ratio;
    if (phasors[i] >= 1.0) {
      phasors[i] = std::fmod(phasors[i], 1.0);

      // NOTE: if the phasor now happens to be exactly 0, this clock pulse will
      // trigger again at the beginning of the next update. this should be ok as
      // long as process() is only called once per update)
      clockPulses[i].trigger();
    }
  }
}

struct RondaWidget : echodalia::EDModuleWidget
{
public:
  RondaWidget(Ronda* ronda)
  {
    constexpr float XG = 2.54;
    constexpr float YG = 2.141666667;
    int i;
    float x;

    setModule(ronda);
    echodalia::EDPanel* panel = createPanel<echodalia::EDPanel>(
      asset::plugin(pluginInstance, "res/panels/Ronda.svg"));
    setPanel(panel);

    addChild(createWidget<ScrewBlack>(Vec(0, 0)));
    addChild(createWidget<ScrewBlack>(Vec(11 * RACK_GRID_WIDTH, 0)));
    addChild(createWidget<ScrewSilver>(Vec(0, RACK_GRID_HEIGHT - 15)));
    addChild(createWidget<ScrewSilver>(
      Vec(11 * RACK_GRID_WIDTH, RACK_GRID_HEIGHT - 15)));

    echodalia::ParamSegmentDisplay* sd =
      createWidget<echodalia::ParamSegmentDisplay>(mm2px(Vec(20.2, 14 * YG)));
    sd->rackModule = ronda;
    sd->paramId = Ronda::FREQ_PARAM;
    sd->length = 6;
    addChild(sd);

    addParam(createParamCentered<RoundBlackKnob>(
      mm2px(Vec(12 * XG, 9 * YG - 1.612)), ronda, Ronda::FREQ_PARAM));

    for (i = 0, x = 3 * XG; i < Ronda::PHASORS_LEN; i++, x += 6 * XG) {
      /* all columns */
      addParam(createParamCentered<RoundSmallBlackKnob>(
        mm2px(Vec(x, 19 * YG)), ronda, Ronda::RATE1_PARAM + i));
      addInput(createInputCentered<PJ301MPort>(
        mm2px(Vec(x, 23 * YG)), ronda, Ronda::RATE1_INPUT + i));
      addParam(createParamCentered<RoundSmallBlackKnob>(
        mm2px(Vec(x, 30 * YG)), ronda, Ronda::PHASE1_PARAM + i));
      addInput(createInputCentered<PJ301MPort>(
        mm2px(Vec(x, 34 * YG)), ronda, Ronda::PHASE1_INPUT + i));
      addInput(createInputCentered<PJ301MPort>(
        mm2px(Vec(x, 41 * YG)), ronda, Ronda::SYNC1_INPUT + i));
      addOutput(createOutputCentered<PJ301MPort>(
        mm2px(Vec(x, 48 * YG)), ronda, Ronda::PHSR1_OUTPUT + i));
      addOutput(createOutputCentered<PJ301MPort>(
        mm2px(Vec(x, 55 * YG)), ronda, Ronda::CLK1_OUTPUT + i));
      /* last column only */
      if (i == Ronda::PHASORS_LEN - 1) {
        addParam(createParamCentered<VCVButton>(
          mm2px(Vec(x - 3 * XG, 4 * YG)), ronda, Ronda::RESET_PARAM));
        addInput(createInputCentered<PJ301MPort>(
          mm2px(Vec(x, 4 * YG)), ronda, Ronda::RESET_INPUT));
      }
      /* 1st column only */
      else if (!i) {
        addParam(createParamCentered<CKSS>(
          mm2px(Vec(x + 3 * XG, 4 * YG)), ronda, Ronda::RUN_PARAM));
        addInput(createInputCentered<PJ301MPort>(
          mm2px(Vec(x, 4 * YG)), ronda, Ronda::RUN_INPUT));
        addInput(createInputCentered<PJ301MPort>(
          mm2px(Vec(x, 11 * YG)), ronda, Ronda::FREQ_INPUT));
      }
    }
    // setPanelTheme(ronda->panelTheme);
  }
};

Model* modelRonda = createModel<Ronda, RondaWidget>("Ronda");
