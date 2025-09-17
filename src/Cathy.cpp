#include <algorithm>

#include "plugin.hpp"
#include "widgets.hpp"

using namespace rack;

struct Cathy : echodalia::EDModule
{
public:
  // FADER :   FREQ
  //    0% :   0 Hz
  //   25% :   2 Hz
  //  100% :  80 Hz
  static constexpr float SLOW_FREQ_BASE = 81;
  static constexpr float SLOW_FREQ_MULT = 1;
  static constexpr float SLOW_FREQ_OFFS = -1;

  // FADER :          FREQ
  //    0% :    65.4064 Hz
  //   50% :   261.6256 Hz (middle C)
  //  100% : 4308.04224 Hz
  static constexpr float FAST_FREQ_BASE = 425.2635845;
  static constexpr float FAST_FREQ_MULT = 10;
  static constexpr float FAST_FREQ_OFFS = 55.4064;

  static const int X_HISTORY_MAX_LEN = 200;
  static constexpr float X0_DEFAULT = 0.76;

  enum ParamId
  {
    RESET_PARAM,
    VCO_MODE_PARAM,
    FREQ_PARAM,
    FREQ_MOD_PARAM,
    // FREQ_RANGE_PARAM,
    R_PARAM,
    // X0_PARAM,
    STEP_PARAM,
    // POLARITY_PARAM,
    CHAOS_TYPE_PARAM,
    BETA_PARAM,
    PARAMS_LEN
  };
  enum InputId
  {
    RESET_INPUT,
    FREQ_INPUT,
    FREQ_MOD_INPUT,
    R_INPUT,
    STEP_INPUT,
    BETA_INPUT,
    // X0_INPUT,
    INPUTS_LEN
  };
  enum OutputId
  {
    NOISE_OUTPUT,
    // PULSE_OUTPUT,
    OUTPUTS_LEN
  };
  enum LightId
  {
    FREQ_RANGE_LIGHT,
    LIGHTS_LEN
  };
  enum VcoMode
  {
    VCO_OFF,
    VCO_SLOW,
    VCO_FAST
  };
  // enum Polarity
  // {
  //   UNIPOLAR,
  //   BIPOLAR
  // };
  enum ChaosType
  {
    CHAOS_LOGISTIC,
    CHAOS_GAUSS,
    CHAOS_TENT,
    CHAOS_PINCER,
    CHAOS_DYADIC,
    CHAOS_TYPES_LEN
  };

  Cathy();
  void process(const ProcessArgs& args) override;

  float getVcoState() { return _vcoState; }

  void resetVcoState() { _vcoState = 0; }

  /*
   * return number of times clock wrapped around 0
   * (for normal usage, this should only be 1 or 0)
   */
  int advanceVcoState(float delta);

  float getX();

  void setX(float x);

  void iterateChaos(float r,
                    float beta,
                    ChaosType chaos_type,
                    bool auto_reset = true);

  void resizeXHistory(unsigned int size, bool force = false);

  void resetXHistory(ChaosType ct = CHAOS_LOGISTIC);

private:
  VcoMode _vcoMode;
  // ChaosType _chaosType;
  int _dyadicBand;
  int _iteration;
  float _numDyadicBands = 500;
  // float _r;
  float _vcoState;
  std::list<float> _xHistoryFull;
  std::list<float> _xHistory;
  float _xHistorySum;
  float _xAmpHistorySum;
  // dsp::BooleanTrigger _resetXButton;
  // dsp::BooleanTrigger _stepButton;
  dsp::SchmittTrigger _resetXTrigger;
  dsp::SchmittTrigger _stepTrigger;
  dsp::PulseGenerator _pulse;
};

int
Cathy::advanceVcoState(float delta)
{
  _vcoState += delta;
  if (_vcoState >= 1.0) {
    int times = (int)_vcoState;
    _vcoState = std::fmod(_vcoState, 1.0);
    return times;
  }
  return 0;
}

float
Cathy::getX()
{
  if (_xHistory.empty()) {
    return 0.f;
  }
  return _xHistory.front();
}

void
Cathy::setX(float x)
{
  _xHistorySum += x;
  _xHistorySum -= _xHistory.back();
  _xAmpHistorySum += std::abs(0.5 - x);
  _xAmpHistorySum -= std::abs(0.5 - _xHistory.back());
  _xHistoryFull.push_front(x);
  _xHistoryFull.pop_back();
  _xHistory.push_front(x);
  _xHistory.pop_back();
}

void
Cathy::resizeXHistory(unsigned int size, bool force)
{
  if ((!force) && (_xHistory.size() == size)) {
    return;
  }

  _xHistory = std::list<float>(_xHistoryFull);
  _xHistory.resize(std::min(size, (unsigned int)_xHistoryFull.size()));
  _xHistorySum = 0;
  for (const float& x : _xHistory) {
    _xHistorySum += x;
  }
}

void
Cathy::resetXHistory(ChaosType ct)
{
  float x0 = (ct == CHAOS_DYADIC) ? 0.0 : X0_DEFAULT;
  _xHistoryFull = std::list<float>(X_HISTORY_MAX_LEN, (const float&)x0);
  resizeXHistory(_xHistory.size(), true);
}

void
Cathy::iterateChaos(float r, float beta, ChaosType chaos_type, bool auto_reset)
{
  float x = getX();
  float new_x = 0;
  if (chaos_type == CHAOS_DYADIC) {
    // _numDyadicBands = std::min(500.0, r * 2000.0) + 6;
    // r = std::pow(47, r) + 2;
    beta = math::rescale(beta, 0.0, 1.0, 2.0, 8.0);
    new_x = std::fmod(beta * x, 1.0);
    if ((x == new_x) || (_iteration++ >= std::pow(47, r) + 2)) {
      if (_dyadicBand < _numDyadicBands) {
        new_x = std::sqrt(_dyadicBand++ / _numDyadicBands);
        // new_x = _dyadicBand++ / _numDyadicBands;
      } else {
        new_x = 0;
        _dyadicBand = 0;
      }
      _iteration = 0;
    }
  } else {
    switch (chaos_type) {
      case CHAOS_LOGISTIC:
        r = math::rescale(r, 0.0, 1.0, 3.4, 4.0);
        new_x = r * x * (1 - x);
        break;
      case CHAOS_TENT:
      case CHAOS_PINCER:
        r = math::rescale(r, 0.0, 1.0, 1.02, 2.0);
        new_x = r * std::min(x, 1 - x);
        break;
      case CHAOS_GAUSS:
        beta = math::rescale(beta, 0.0, 1.0, 0.39, 0.45);
        r = math::rescale(r, 0.0, 1.0, 3.5, 6.5);
        new_x = std::exp(-r * std::pow(x - beta, 2));
        break;
      default:
        break;
    }
    if ((x == new_x) && auto_reset) {
      new_x = X0_DEFAULT;
    }
  }
  // if (auto_reset && (x == new_x)) {
  setX(new_x);
}

Cathy::Cathy()
{
  config(PARAMS_LEN, INPUTS_LEN, OUTPUTS_LEN, LIGHTS_LEN);
  configSwitch(VCO_MODE_PARAM,
               VCO_SLOW,
               VCO_FAST,
               VCO_SLOW,
               "VCO freq. range",
               { "Slow", "Fast" });
  configParam(FREQ_PARAM,
              0.f,
              1.f,
              0.5f,
              "VCO frequency",
              " Hz",
              SLOW_FREQ_BASE,
              SLOW_FREQ_MULT,
              SLOW_FREQ_OFFS);
  configParam(FREQ_MOD_PARAM, -1.f, 1.f, 0.f, "Frequency modulation depth");
  configParam(R_PARAM, 0.0, 1.0, 0.0, "Chaos");
  configParam(BETA_PARAM, 0.0, 1.0, 0.0, "Beta factor");
  configButton(RESET_PARAM, "Reset");
  configButton(STEP_PARAM, "Step");
  // configSwitch(POLARITY_PARAM,
  //              UNIPOLAR,
  //              BIPOLAR,
  //              UNIPOLAR,
  //              "Output voltage range",
  //              { "+10V (unipolar)", "±5V (bipolar)" });
  configSwitch(CHAOS_TYPE_PARAM,
               CHAOS_LOGISTIC,
               CHAOS_TYPES_LEN - 1,
               CHAOS_LOGISTIC,
               "Chaos type",
               { "Logistic", "Gauss", "Tent", "Pincer", "Dyadic" });
  configInput(FREQ_INPUT, "Frequency (1V/Oct)");
  configInput(FREQ_MOD_INPUT, "Frequency modulation");
  configInput(R_INPUT, "Chaos");
  configInput(RESET_INPUT, "Reset");
  configInput(STEP_INPUT, "Step");
  configOutput(NOISE_OUTPUT, "Noise");

  resetXHistory();
}

void
Cathy::process(const ProcessArgs& args)
{
  VcoMode vco_mode = (VcoMode)getParam(VCO_MODE_PARAM).getValue();
  ParamQuantity* freq_pq = getParamQuantity(FREQ_PARAM);
  if (!freq_pq) {
    return;
  }
  // we only have to update the frequency ParamQuantity when _vcoMode changes
  if (vco_mode != (VcoMode)_vcoMode) {
    if (vco_mode == VCO_SLOW) {
      freq_pq->displayBase = SLOW_FREQ_BASE;
      freq_pq->displayMultiplier = SLOW_FREQ_MULT;
      freq_pq->displayOffset = SLOW_FREQ_OFFS;
    } else if (vco_mode == VCO_FAST) {
      freq_pq->displayBase = FAST_FREQ_BASE;
      freq_pq->displayMultiplier = FAST_FREQ_MULT;
      freq_pq->displayOffset = FAST_FREQ_OFFS;
    }
  }
  _vcoMode = vco_mode;
  getLight(FREQ_RANGE_LIGHT).setBrightness(vco_mode == VCO_FAST);

  ChaosType ct = (ChaosType)getParam(CHAOS_TYPE_PARAM).getValue();
  float r =
    (getInput(R_INPUT).getVoltage() / 5.0) + getParam(R_PARAM).getValue();
  r = math::clamp(r, 0.0, 1.0);
  resizeXHistory((r < 0.545) ? 10 : (r < 0.565) ? 20 : 50);
  float beta = getParam(BETA_PARAM).getValue();

  // _chaosType = ct;
  // _r = r;

  // post-processing - polarize, compress or distort, amplify
  float noise = getX();
  float noise_amp;
  switch (ct) {
    case CHAOS_TENT:
      noise -= 0.5;
      r = math::rescale(r, 0.0, 1.0, 0.02, 1.0);
      beta = math::rescale(beta, 0.0, 1.0, 0.9, 0.0);
      float nb;
      if (r > 0) {
        if ((noise > 0)) {
          noise = std::fmin(r / 2, noise);
          nb = noise * beta;
          noise = nb + (noise - nb) / r;
        } else if ((noise < 0)) {
          noise = std::fmax(-std::pow(r, 2) / 2, noise);
          nb = noise * beta;
          noise = nb + (noise - nb) / std::pow(r, 2);
        }
      }
      noise_amp = noise * 10;
      break;
    case CHAOS_PINCER:
      noise -= 0.5;
      r = math::rescale(r, 0.0, 1.0, 0.02, 1.0);
      beta = math::rescale(beta, 0.0, 1.0, 0.05, 0.5);
      if ((noise > 0)) {
        noise += beta * (1 - r);
      } else if ((noise < 0)) {
        noise -= beta * (1 - std::pow(r, 2));
      }
      noise_amp = noise * 10;
      break;
    default:
      noise -= (_xHistorySum / _xHistory.size());
      noise_amp = noise * 10;
      break;
  }

  getOutput(NOISE_OUTPUT).setVoltage(math::clamp(noise_amp, -5.0, 5.0));

  bool did_reset = false;
  if (_resetXTrigger.process(getInput(RESET_INPUT).getVoltage() ||
                             getParam(RESET_PARAM).getValue())) {
    if (ct == CHAOS_DYADIC) {
      _iteration = 0;
      _dyadicBand = 0;
    }
    resetXHistory(ct);
    did_reset = true;
    for (int i = 0; i < 10; i++) {
      iterateChaos(r, beta, ct);
    }
  }
  if (_stepTrigger.process(getInput(STEP_INPUT).getVoltage() ||
                           getParam(STEP_PARAM).getValue()) &&
      !did_reset) {
    _vcoState = 1.0;
  }

  float fm =
    getInput(FREQ_INPUT).getVoltage() + (getParam(FREQ_MOD_PARAM).getValue() *
                                         getInput(FREQ_MOD_INPUT).getVoltage());
  float freq = freq_pq->getDisplayValue() * dsp::exp2_taylor5(fm);
  for (int i = advanceVcoState(args.sampleTime * freq); i > 0; i--) {
    iterateChaos(r, beta, ct);
  }
}

struct CathyWidget : echodalia::EDModuleWidget
{
  CathyWidget(Cathy* cathy)
  {
    constexpr float XG = 1.27;
    constexpr float YG = 2.141666667;

    setModule(cathy);
    echodalia::EDPanel* panel = createPanel<echodalia::EDPanel>(
      asset::plugin(pluginInstance, "res/panels/Cathy.svg"));
    setPanel(panel);

    addChild(createWidget<ScrewBlack>(Vec(0, 0)));
    addChild(createWidget<ScrewBlack>(Vec(4 * RACK_GRID_WIDTH, 0)));
    addChild(createWidget<ScrewSilver>(Vec(0, RACK_GRID_HEIGHT - 15)));
    addChild(createWidget<ScrewSilver>(
      Vec(4 * RACK_GRID_WIDTH, RACK_GRID_HEIGHT - 15)));

    RoundBlackKnob* ct_param = createParamCentered<RoundBlackKnob>(
      mm2px(Vec(6 * XG, 12 * YG)), cathy, Cathy::CHAOS_TYPE_PARAM);
    ct_param->minAngle = 0.5235987756;
    ct_param->maxAngle = 2.617993878;
    addParam(ct_param);
    addParam(createParamCentered<RoundSmallBlackKnob>(
      mm2px(Vec(5 * XG, 20 * YG)), cathy, Cathy::R_PARAM));
    addInput(createInputCentered<PJ301MPort>(
      mm2px(Vec(5 * XG, 24.25 * YG)), cathy, Cathy::R_INPUT));
    addParam(createParamCentered<RoundSmallBlackKnob>(
      mm2px(Vec(15 * XG, 20 * YG)), cathy, Cathy::BETA_PARAM));
    addInput(createInputCentered<PJ301MPort>(
      mm2px(Vec(15 * XG, 24.25 * YG)), cathy, Cathy::BETA_INPUT));
    addParam(createParamCentered<VCVButton>(
      mm2px(Vec(5 * XG, 31 * YG)), cathy, Cathy::STEP_PARAM));
    addInput(createInputCentered<PJ301MPort>(
      mm2px(Vec(5 * XG, 35 * YG)), cathy, Cathy::STEP_INPUT));
    addParam(createParamCentered<VCVButton>(
      mm2px(Vec(15 * XG, 31 * YG)), cathy, Cathy::RESET_PARAM));
    addInput(createInputCentered<PJ301MPort>(
      mm2px(Vec(15 * XG, 35 * YG)), cathy, Cathy::RESET_INPUT));
    addParam(createParamCentered<RoundSmallBlackKnob>(
      mm2px(Vec(5 * XG, 42 * YG)), cathy, Cathy::FREQ_PARAM));
    addParam(
      createLightParamCentered<VCVLightLatch<SmallSimpleLight<WhiteLight>>>(
        mm2px(Vec(5 * XG, 46 * YG)),
        cathy,
        Cathy::VCO_MODE_PARAM,
        Cathy::FREQ_RANGE_LIGHT));
    addInput(createInputCentered<PJ301MPort>(
      mm2px(Vec(5 * XG, 50 * YG)), cathy, Cathy::FREQ_INPUT));
    addParam(createParamCentered<RoundSmallBlackKnob>(
      mm2px(Vec(15 * XG, 42 * YG)), cathy, Cathy::FREQ_MOD_PARAM));
    addInput(createInputCentered<PJ301MPort>(
      mm2px(Vec(15 * XG, 46.25 * YG)), cathy, Cathy::FREQ_MOD_INPUT));
    addOutput(createOutputCentered<PJ301MPort>(
      mm2px(Vec(15 * XG, 54 * YG)), cathy, Cathy::NOISE_OUTPUT));
  }
};

Model* modelCathy = createModel<Cathy, CathyWidget>("Cathy");
