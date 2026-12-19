#pragma once
typedef void Loader;
typedef enum { LoaderDeferredLaunchFlagGui } LoaderDeferredLaunchFlag;
void loader_enqueue_launch(Loader*, const char*, const char*, LoaderDeferredLaunchFlag);
