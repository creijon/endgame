# For whatever links against endgame's libraries (samples, tests): include this file after setting
# BUILD_ROOT. The libraries are in link order, each before the ones it depends on, which is the
# order a static link needs.

EG_ROOT := $(patsubst %/,%,$(dir $(lastword $(MAKEFILE_LIST))))
EG_LIBRARIES := app scene anim dynamics audio graphics input io geo core
EG_LIB_DIR := $(BUILD_ROOT)/endgame/lib

EG_INCLUDES := $(foreach l,$(EG_LIBRARIES),-I$(EG_ROOT)/$(l)/include)
EG_LIB_FILES := $(foreach l,$(EG_LIBRARIES),$(EG_LIB_DIR)/libeg$(l).a)
# libpad is the ps2sdk's, for egInput's Controller.
EG_LIBS := -L$(EG_LIB_DIR) $(foreach l,$(EG_LIBRARIES),-leg$(l)) -lpad
