#include "UT_{{__TOP_MODULE_NAME__}}.hpp"
#if !defined(USE_GSIM)
#include "UT_{{__TOP_MODULE_NAME__}}_dpi.hpp"
#endif

UT{{__TOP_MODULE_NAME__}}::UT{{__TOP_MODULE_NAME__}}() {
    this->dut = new DutUnifiedBase();
    this->init();
};

UT{{__TOP_MODULE_NAME__}}::UT{{__TOP_MODULE_NAME__}}(int argc, char **argv) {
    this->dut = new DutUnifiedBase(argc, argv);
    this->init();
};

UT{{__TOP_MODULE_NAME__}}::UT{{__TOP_MODULE_NAME__}}(char *filename) {
    this->dut = new DutUnifiedBase(filename);
    this->init();
};

UT{{__TOP_MODULE_NAME__}}::UT{{__TOP_MODULE_NAME__}}(char *filename, int argc, char **argv){
    this->dut = new DutUnifiedBase(filename, argc, argv);
    this->init();
};

UT{{__TOP_MODULE_NAME__}}::UT{{__TOP_MODULE_NAME__}}(std::initializer_list<const char *> args){
    this->dut = new DutUnifiedBase(args);
    this->init();
}


UT{{__TOP_MODULE_NAME__}}::~UT{{__TOP_MODULE_NAME__}}()
{
    {% if __HAS_VPI_VIEWS__ %}
    if (this->vpi_backend) this->vpi_backend->Close();
    {% endif %}
    delete this->dut;
    this->dut = nullptr;
    for (auto const& [key, val] : this->signal_map) {
        delete val;
    }
    this->signal_map.clear();
    delete this->xcfg;
    this->xcfg = nullptr;
    // Finished {{__TOP_MODULE_NAME__}}
}

void UT{{__TOP_MODULE_NAME__}}::init()
{
    /*
{{__COMMENTS__}}
    */

    // initialize {{__TOP_MODULE_NAME__}}
{{__XDATA_INIT__}}

    // bind {{__TOP_MODULE_NAME__}} pins
{{__XDATA_BIND__}}

    // add {{__TOP_MODULE_NAME__}} ports
{{__XPORT_ADD__}}

    this->xclock.ReInit(this->dut->pxcStep, this->dut->pSelf, {}, {});
#if defined(USE_GSIM)
    this->xclock.SetFastMode(FastMode::ONLY_STEP_RIS);
#endif
    this->xclock.Add(this->xport);
    this->xcfg = new XSignalCFG(this->dut->GetXSignalCFGPath(), this->dut->GetXSignalCFGBasePtr(), "{{__CONFIG_MODEL_ID__}}");

    // create subport
{{__XPORT_CASCADED_SGN__}}

}

void UT{{__TOP_MODULE_NAME__}}::InitClock(XData &clk)
{
    this->xclock.Add(clk);
}
