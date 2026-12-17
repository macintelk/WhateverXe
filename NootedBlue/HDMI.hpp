//  Copyright © 2022-2023 ChefKiss Inc. Licensed under the Thou Shalt Not Profit License version 1.0. See LICENSE for
//  details.

#pragma once

#include <IOKit/IOService.h>
#include <Headers/kern_patcher.hpp>
#include <Headers/kern_util.hpp>

template<typename T>
class ObjectField
{
	static constexpr UInt32 InvalidOffset = 0xFFFFFFFF;

	UInt32 offset{InvalidOffset};

public:
	constexpr ObjectField() { }

	constexpr ObjectField(const UInt32 offset) :
		offset{offset}
	{ }

	void operator=(const UInt32 other)
	{
		assert(this->offset == InvalidOffset);
		this->offset = other;
	}

	ObjectField<T> operator+(const UInt32 value) const
	{
		assert(this->offset != InvalidOffset);
		return ObjectField<T>{this->offset + value};
	}

	T& operator()(void* const obj) const
	{
		assert(obj != nullptr);
		assert(this->offset != InvalidOffset);
		return getMember<T>(obj, this->offset);
	}
};

struct GFXHDAController
{
	ObjectField<IOService*> provider{0x98};
	ObjectField<UInt32>     vendorID;
	ObjectField<UInt32>     deviceID;
	ObjectField<UInt16>     integratedCodecAddressMask;
	ObjectField<UInt16>     codecAddressMask;
	ObjectField<bool>       useRirb;
	ObjectField<UInt32>     inputSampleLatency;
	ObjectField<UInt8>      intIndex;
	ObjectField<UInt32>     timeIntervalFilterOrder;
	ObjectField<UInt32>     outputSampleLatency;
	ObjectField<UInt32>     inputSafetyOffset;
	ObjectField<UInt32>     outputSafetyOffset;
	ObjectField<UInt32>     inputSafetyOffsetLowPower;
	ObjectField<UInt32>     outputSafetyOffsetLowPower;
	ObjectField<UInt32>     inputEntrySize;
	ObjectField<UInt32>     outputEntrySize;
	ObjectField<bool>       regAccessReady;

	GFXHDAController()
	{
			this->vendorID                   = 0xEF0;
			this->deviceID                   = 0xEF4;
			this->integratedCodecAddressMask = 0x2CA;
			this->codecAddressMask           = 0x2CC;
			this->useRirb                    = 0x414;
			this->timeIntervalFilterOrder    = 0x418;
			this->intIndex                   = 0xE69;
			this->inputSampleLatency         = 0xE6C;
			this->outputSampleLatency        = 0xE70;
			this->inputSafetyOffset          = 0xE74;
			this->outputSafetyOffset         = 0xE78;
			this->inputSafetyOffsetLowPower  = 0xE7C;
			this->outputSafetyOffsetLowPower = 0xE80;
			this->inputEntrySize             = 0x420;
			this->outputEntrySize            = 0x424;
			this->regAccessReady             = 0xEDC;
	}
};


class HDMI {
	
	GFXHDAController  controller;
	OSMetaClass*      orgFunctionGroupTahiti{nullptr};
	OSMetaClass*      orgWidget1002AAA0{nullptr};
	mach_vm_address_t orgProbe{0};
	mach_vm_address_t orgCreateAppleHDAFunctionGroup{0};
	mach_vm_address_t orgCreateAppleHDAWidget{0};
	
    public:
    static HDMI *callback;
    void init();
    bool processKext(KernelPatcher &patcher, size_t id, mach_vm_address_t slide, size_t size);
	
private:
	static IOService* wrapProbe(IOService* that, IOService* provider, SInt32* score);
	static void*      wrapCreateAppleHDAFunctionGroup(void* devId);
	static void*      wrapCreateAppleHDAWidget(void* devId);
	
};

