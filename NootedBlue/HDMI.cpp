//  Copyright © 2022-2023 ChefKiss Inc. Licensed under the Thou Shalt Not Profit License version 1.0. See LICENSE for
//  details.

#include "HDMI.hpp"
#include "kern_nblue.hpp"
#include "kern_patcherplus.hpp"
#include <Headers/kern_api.hpp>

static const char *pathAppleGFXHDA = "/System/Library/Extensions/AppleGFXHDA.kext/Contents/MacOS/AppleGFXHDA";

static KernelPatcher::KextInfo kextAppleGFXHDA {"com.apple.driver.AppleGFXHDA", &pathAppleGFXHDA, 1, {true}, {},
    KernelPatcher::KextInfo::Unloaded};

static const char *pathAppleHDAController =
"/EFI/OC/Kexts/SimpleHDA.kext/Contents/Resources/Payload/AppleHDA.kext/Contents/PlugIns/AppleHDAController.kext/Contents/MacOS/AppleHDAController";
static KernelPatcher::KextInfo kextAppleHDAController {"com.apple.driver.AppleHDAController", &pathAppleHDAController, 1, {true}, {},
    KernelPatcher::KextInfo::Unloaded};

HDMI *HDMI::callback = nullptr;

void HDMI::init() {
    callback = this;
    lilu.onKextLoadForce(&kextAppleGFXHDA);
    //lilu.onKextLoadForce(&kextAppleHDAController);
	
	lilu.onKextLoadForce(
		  nullptr, 0,
		  [](void *user, KernelPatcher &patcher, size_t index, mach_vm_address_t address, size_t size) {
			  static_cast<HDMI *>(user)->processKext(patcher, index, address, size);
		  },this);
	
}

bool isAlreadyRouted(KernelPatcher& patcher, const size_t id, const char* const symbol,
					 const mach_vm_address_t slide, const size_t size)
{
	const auto from = patcher.solveSymbol(id, symbol, slide, size);
	if (from == 0) {
		patcher.clearError();
		return false;
	}

	const auto* const bytes = reinterpret_cast<const UInt8*>(from);
	return bytes[0] == 0xE9 || bytes[0] == 0xEB || (bytes[0] == 0xFF && bytes[1] == 0x25);
}

bool HDMI::processKext(KernelPatcher &patcher, size_t id, mach_vm_address_t slide, size_t size) {
	
	return false;
	
    if (kextAppleGFXHDA.loadIndex == id) {
       

		KernelPatcher::SolveRequest solveRequests[] = {
			
			{"__ZTVN33AppleGFXHDAFunctionGroup_8086280C9MetaClassE", this->orgFunctionGroupTahiti},
			{"__ZTVN26AppleGFXHDAWidget_8086280F9MetaClassE", this->orgWidget1002AAA0},
		};
		PANIC_COND(!patcher.solveMultiple(id, solveRequests, slide, size, true), "AGFXHDA", "Failed to solve symbols");

		// Another plugin (AppleALC routes AppleGFXHDAController::probe) may have installed a short jump on a
		// symbol we also route.  Lilu panics when a long multiroute is attempted on top of a short route, so
		// filter the already-routed symbols out; the plugin that owns them keeps handling them.
		KernelPatcher::RouteRequest routeRequests[] = {
			{"__ZN21AppleGFXHDAController5probeEP9IOServicePi", wrapProbe, this->orgProbe},
			{"__ZN31AppleGFXHDAFunctionGroupFactory27createAppleHDAFunctionGroupEP11DevIdStruct",
			 wrapCreateAppleHDAFunctionGroup, this->orgCreateAppleHDAFunctionGroup},
			{"__ZN24AppleGFXHDAWidgetFactory20createAppleHDAWidgetEP11DevIdStruct", wrapCreateAppleHDAWidget,
			 this->orgCreateAppleHDAWidget},
		};

		auto routed = true;
		for (auto& request : routeRequests) {
			if (isAlreadyRouted(patcher, id, request.symbol, slide, size)) {
				SYSLOG("AGFXHDA", "`%s` is already routed by another plugin; leaving it to that plugin",
					   request.symbol);
				continue;
			}

			routed &= patcher.routeMultipleLong(id, &request, 1, slide, size);
		}

		PANIC_COND(!routed, "AGFXHDA", "Failed to route symbols");

        return true;
    } else if (kextAppleHDAController.loadIndex == id) {

        /*auto catalina = getKernelVersion() == KernelVersion::Catalina;

        if (!catalina){

        static const uint8_t f[] = {0x83, 0x7E, 0x0C, 0x00, 0x75};
        static const uint8_t r[] = {0x90, 0x90, 0x90, 0x90, 0xEB};
        
        LookupPatchPlus patches[] = {
            {&kextAppleHDAController, f, r, 1},

        };
        SYSLOG_COND(!LookupPatchPlus::applyAll(patcher, patches, slide, size), "kextAppleHDAController", "Failed to apply patches: %d",
            patcher.getError());
        }
		
		return true;*/
     }

    return false;
}

IOService* HDMI::wrapProbe(IOService* that, IOService* provider, SInt32* score)
{
	const auto dev = OSDynamicCast(IOPCIDevice, provider);
	if (dev == nullptr) { return FunctionCast(wrapProbe, callback->orgProbe)(that, provider, score); }

	const auto vendorID = WIOKit::readPCIConfigValue(dev, WIOKit::kIOPCIConfigVendorID);
	const auto deviceID = WIOKit::readPCIConfigValue(dev, WIOKit::kIOPCIConfigDeviceID);

	//provider->setName("HDAU");

	//UInt8 bytes[] = {0x00};
	//dev->setProperty("built-in", bytes, sizeof(bytes));


	callback->controller.provider(that)                   = provider;
	callback->controller.vendorID(that)                   = vendorID;
	callback->controller.deviceID(that)                   = deviceID;
	callback->controller.integratedCodecAddressMask(that) = 0x1;
	callback->controller.codecAddressMask(that)           = 0x1;
	callback->controller.useRirb(that)                    = true;
	callback->controller.timeIntervalFilterOrder(that)    = 9;
	callback->controller.intIndex(that)                   = 1;
	callback->controller.inputSampleLatency(that)         = 1;
	callback->controller.outputSampleLatency(that)        = 1;
	callback->controller.inputSafetyOffset(that)          = 0x28;
	callback->controller.outputSafetyOffset(that)         = 0x28;
	callback->controller.inputSafetyOffsetLowPower(that)  = 0x28;
	callback->controller.outputSafetyOffsetLowPower(that) = 0x28;
	callback->controller.inputEntrySize(that)             = 0x3000;
	callback->controller.outputEntrySize(that)            = 0x3000;
	callback->controller.regAccessReady(that)             = true;

	//*score = 1;

	//char hdaGfxBytes[] = "onboard-1";
	//dev->setProperty("hda-gfx", hdaGfxBytes, sizeof(hdaGfxBytes));


	return that;
}

void* HDMI::wrapCreateAppleHDAFunctionGroup(void* devId)
{
	const auto vendorID = getMember<UInt16>(devId, 0x2);
	const auto deviceID = getMember<UInt32>(devId, 0x8);

	return callback->orgFunctionGroupTahiti->alloc();
	
	//return FunctionCast(wrapCreateAppleHDAFunctionGroup, callback->orgCreateAppleHDAFunctionGroup)(devId);
}

void* HDMI::wrapCreateAppleHDAWidget(void* devId)
{
	auto vendorID = getMember<UInt16>(devId, 0x2);
	auto deviceID = getMember<UInt32>(devId, 0x8);

	return callback->orgWidget1002AAA0->alloc();
	
	//return FunctionCast(wrapCreateAppleHDAWidget, callback->orgCreateAppleHDAWidget)(devId);
}
