// requiem_vk_linux.c — Dynamic Vulkan 1.3 + X11 Studio Window Host for Linux (ZERO libvulkan-dev / libx11-dev!)
// Dynamically loads libvulkan.so.1 and libX11.so.6 via dlopen (exact Redshot Linux pattern),
// rasterizes Blood ui.engine FrameBuffers into a 32-bit BGRA backbuffer, and presents via Vulkan 1.3!

#define _GNU_SOURCE
#include "requiem_vk_raster.h"

#if defined(__linux__)
#include <vulkan/vulkan.h>
#include <dlfcn.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#ifndef VK_KHR_XLIB_SURFACE_EXTENSION_NAME
#define VK_KHR_XLIB_SURFACE_EXTENSION_NAME "VK_KHR_xlib_surface"
#endif
#ifndef VK_STRUCTURE_TYPE_XLIB_SURFACE_CREATE_INFO_KHR
#define VK_STRUCTURE_TYPE_XLIB_SURFACE_CREATE_INFO_KHR ((VkStructureType)1000004000)
#endif

typedef struct _ReqDisplay ReqDisplay;
typedef unsigned long ReqWindow;
typedef unsigned long ReqAtom;
typedef unsigned long ReqTime;

typedef struct {
    VkStructureType sType;
    const void     *pNext;
    VkFlags         flags;
    ReqDisplay     *dpy;
    ReqWindow       window;
} ReqVkXlibSurfaceCreateInfoKHR;

typedef VkResult (VKAPI_PTR *PFN_reqVkCreateXlibSurfaceKHR)(
    VkInstance, const ReqVkXlibSurfaceCreateInfoKHR *, const VkAllocationCallbacks *, VkSurfaceKHR *);

typedef struct {
    int type; unsigned long serial; int send_event; ReqDisplay *display; ReqWindow window;
    ReqWindow root; ReqWindow subwindow; ReqTime time; int x, y; int x_root, y_root;
    unsigned int state; unsigned int keycode; int same_screen;
} ReqXKeyEvent;

typedef struct {
    int type; unsigned long serial; int send_event; ReqDisplay *display; ReqWindow window;
    ReqWindow root; ReqWindow subwindow; ReqTime time; int x, y; int x_root, y_root;
    unsigned int state; unsigned int button; int same_screen;
} ReqXButtonEvent;

typedef struct {
    int type; unsigned long serial; int send_event; ReqDisplay *display; ReqWindow window;
    ReqWindow root; ReqWindow subwindow; ReqTime time; int x, y; int x_root, y_root;
    unsigned int state; char is_hint; int same_screen;
} ReqXMotionEvent;

typedef struct {
    int type; unsigned long serial; int send_event; ReqDisplay *display; ReqWindow event;
    ReqWindow window; int x, y; int width, height; int border_width; ReqWindow above; int override_redirect;
} ReqXConfigureEvent;

typedef struct {
    int type; unsigned long serial; int send_event; ReqDisplay *display; ReqWindow window;
    ReqAtom message_type; int format;
    union { char b[20]; short s[10]; long l[5]; } data;
} ReqXClientMessageEvent;

typedef union {
    int                    type;
    ReqXKeyEvent           xkey;
    ReqXButtonEvent        xbutton;
    ReqXMotionEvent        xmotion;
    ReqXConfigureEvent     xconfigure;
    ReqXClientMessageEvent xclient;
    long                   pad[24];
} ReqXEvent;

typedef ReqDisplay *(*pfn_XOpenDisplay)(const char *);
typedef int (*pfn_XCloseDisplay)(ReqDisplay *);
typedef int (*pfn_XDefaultScreen)(ReqDisplay *);
typedef ReqWindow (*pfn_XRootWindow)(ReqDisplay *, int);
typedef ReqWindow (*pfn_XCreateSimpleWindow)(ReqDisplay *, ReqWindow, int, int, unsigned int, unsigned int, unsigned int, unsigned long, unsigned long);
typedef int (*pfn_XDestroyWindow)(ReqDisplay *, ReqWindow);
typedef int (*pfn_XMapWindow)(ReqDisplay *, ReqWindow);
typedef int (*pfn_XStoreName)(ReqDisplay *, ReqWindow, const char *);
typedef int (*pfn_XSelectInput)(ReqDisplay *, ReqWindow, long);
typedef int (*pfn_XPending)(ReqDisplay *);
typedef int (*pfn_XNextEvent)(ReqDisplay *, ReqXEvent *);
typedef int (*pfn_XFlush)(ReqDisplay *);
typedef int (*pfn_XConnectionNumber)(ReqDisplay *);
typedef ReqAtom (*pfn_XInternAtom)(ReqDisplay *, const char *, int);
typedef int (*pfn_XSetWMProtocols)(ReqDisplay *, ReqWindow, ReqAtom *, int);
typedef int (*pfn_XLookupString)(ReqXKeyEvent *, char *, int, unsigned long *, void *);

typedef struct {
    void *vk_so;
    PFN_vkGetInstanceProcAddr get_inst_proc;
    PFN_vkCreateInstance CreateInstance;
    PFN_vkDestroyInstance DestroyInstance;
    PFN_vkEnumeratePhysicalDevices EnumeratePhysicalDevices;
    PFN_vkGetPhysicalDeviceProperties GetPhysicalDeviceProperties;
    PFN_vkGetPhysicalDeviceQueueFamilyProperties GetPhysicalDeviceQueueFamilyProperties;
    PFN_vkGetPhysicalDeviceMemoryProperties GetPhysicalDeviceMemoryProperties;
    PFN_vkCreateDevice CreateDevice;
    PFN_vkGetDeviceProcAddr GetDeviceProcAddr;
    PFN_reqVkCreateXlibSurfaceKHR CreateXlibSurfaceKHR;
    PFN_vkDestroySurfaceKHR DestroySurfaceKHR;
    PFN_vkGetPhysicalDeviceSurfaceSupportKHR GetPhysicalDeviceSurfaceSupportKHR;
    PFN_vkGetPhysicalDeviceSurfaceCapabilitiesKHR GetPhysicalDeviceSurfaceCapabilitiesKHR;
    PFN_vkGetPhysicalDeviceSurfaceFormatsKHR GetPhysicalDeviceSurfaceFormatsKHR;
    PFN_vkGetPhysicalDeviceSurfacePresentModesKHR GetPhysicalDeviceSurfacePresentModesKHR;
    PFN_vkDestroyDevice DestroyDevice;
    PFN_vkGetDeviceQueue GetDeviceQueue;
    PFN_vkDeviceWaitIdle DeviceWaitIdle;
    PFN_vkCreateSwapchainKHR CreateSwapchainKHR;
    PFN_vkDestroySwapchainKHR DestroySwapchainKHR;
    PFN_vkGetSwapchainImagesKHR GetSwapchainImagesKHR;
    PFN_vkAcquireNextImageKHR AcquireNextImageKHR;
    PFN_vkQueuePresentKHR QueuePresentKHR;
    PFN_vkCreateCommandPool CreateCommandPool;
    PFN_vkDestroyCommandPool DestroyCommandPool;
    PFN_vkAllocateCommandBuffers AllocateCommandBuffers;
    PFN_vkResetCommandBuffer ResetCommandBuffer;
    PFN_vkBeginCommandBuffer BeginCommandBuffer;
    PFN_vkEndCommandBuffer EndCommandBuffer;
    PFN_vkCmdPipelineBarrier CmdPipelineBarrier;
    PFN_vkCmdCopyBufferToImage CmdCopyBufferToImage;
    PFN_vkQueueSubmit QueueSubmit;
    PFN_vkCreateSemaphore CreateSemaphore;
    PFN_vkDestroySemaphore DestroySemaphore;
    PFN_vkCreateFence CreateFence;
    PFN_vkDestroyFence DestroyFence;
    PFN_vkWaitForFences WaitForFences;
    PFN_vkResetFences ResetFences;
    PFN_vkCreateBuffer CreateBuffer;
    PFN_vkDestroyBuffer DestroyBuffer;
    PFN_vkGetBufferMemoryRequirements GetBufferMemoryRequirements;
    PFN_vkAllocateMemory AllocateMemory;
    PFN_vkFreeMemory FreeMemory;
    PFN_vkBindBufferMemory BindBufferMemory;
    PFN_vkMapMemory MapMemory;
    PFN_vkUnmapMemory UnmapMemory;

    VkInstance instance;
    VkSurfaceKHR surface;
    VkPhysicalDevice phys_dev;
    uint32_t queue_family;
    VkDevice device;
    VkQueue queue;
    VkCommandPool cmd_pool;
    VkCommandBuffer cmd_buf;
    VkSemaphore sem_avail;
    VkSemaphore sem_done;
    VkFence fence;
    VkSwapchainKHR swapchain;
    uint32_t swap_w, swap_h, img_count;
    VkImage images[8];
    VkBuffer staging_buf;
    VkDeviceMemory staging_mem;
    void *staging_ptr;
    size_t staging_cap;
    char gpu_name[256];
    int swap_is_bgra;
} ReqLinuxVk;

static struct {
    void *x11_so;
    pfn_XOpenDisplay XOpenDisplay;
    pfn_XCloseDisplay XCloseDisplay;
    pfn_XDefaultScreen XDefaultScreen;
    pfn_XRootWindow XRootWindow;
    pfn_XCreateSimpleWindow XCreateSimpleWindow;
    pfn_XDestroyWindow XDestroyWindow;
    pfn_XMapWindow XMapWindow;
    pfn_XStoreName XStoreName;
    pfn_XSelectInput XSelectInput;
    pfn_XPending XPending;
    pfn_XNextEvent XNextEvent;
    pfn_XFlush XFlush;
    pfn_XConnectionNumber XConnectionNumber;
    pfn_XInternAtom XInternAtom;
    pfn_XSetWMProtocols XSetWMProtocols;
    pfn_XLookupString XLookupString;

    ReqDisplay *dpy;
    ReqWindow   win;
    ReqAtom     wm_delete;
    ReqLinuxVk *vk;
    uint8_t    *fb;
    int         fb_w, fb_h;
    int         closed;
} g_lx;

#define LX_LOAD_INST(c, name) do { (c)->name = (PFN_vk##name)(c)->get_inst_proc((c)->instance, "vk" #name); if (!(c)->name) goto fail; } while (0)
#define LX_LOAD_DEV(c, name)  do { (c)->name = (PFN_vk##name)(c)->GetDeviceProcAddr((c)->device, "vk" #name); if (!(c)->name) goto fail; } while (0)

static uint64_t lx_now_ns(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000000ULL + (uint64_t)ts.tv_nsec;
}

static uint32_t lx_find_mem(ReqLinuxVk *c, uint32_t filter, VkMemoryPropertyFlags props) {
    VkPhysicalDeviceMemoryProperties mp;
    c->GetPhysicalDeviceMemoryProperties(c->phys_dev, &mp);
    for (uint32_t i = 0; i < mp.memoryTypeCount; i++) {
        if ((filter & (1u << i)) && ((mp.memoryTypes[i].propertyFlags & props) == props)) return i;
    }
    return UINT32_MAX;
}

static void lx_destroy_staging(ReqLinuxVk *c) {
    if (c->staging_ptr && c->staging_mem) { c->UnmapMemory(c->device, c->staging_mem); c->staging_ptr = NULL; }
    if (c->staging_buf) { c->DestroyBuffer(c->device, c->staging_buf, NULL); c->staging_buf = VK_NULL_HANDLE; }
    if (c->staging_mem) { c->FreeMemory(c->device, c->staging_mem, NULL); c->staging_mem = VK_NULL_HANDLE; }
    c->staging_cap = 0;
}

static int lx_ensure_staging(ReqLinuxVk *c, size_t need) {
    if (c->staging_cap >= need && c->staging_ptr) return 1;
    lx_destroy_staging(c);
    VkBufferCreateInfo bci = { .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, .size = need, .usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT, .sharingMode = VK_SHARING_MODE_EXCLUSIVE };
    if (c->CreateBuffer(c->device, &bci, NULL, &c->staging_buf) != VK_SUCCESS) return 0;
    VkMemoryRequirements req;
    c->GetBufferMemoryRequirements(c->device, c->staging_buf, &req);
    uint32_t mt = lx_find_mem(c, req.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
    if (mt == UINT32_MAX) { lx_destroy_staging(c); return 0; }
    VkMemoryAllocateInfo mai = { .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .allocationSize = req.size, .memoryTypeIndex = mt };
    if (c->AllocateMemory(c->device, &mai, NULL, &c->staging_mem) != VK_SUCCESS) { lx_destroy_staging(c); return 0; }
    if (c->BindBufferMemory(c->device, c->staging_buf, c->staging_mem, 0) != VK_SUCCESS) { lx_destroy_staging(c); return 0; }
    if (c->MapMemory(c->device, c->staging_mem, 0, need, 0, &c->staging_ptr) != VK_SUCCESS) { lx_destroy_staging(c); return 0; }
    c->staging_cap = need;
    return 1;
}

static int lx_recreate_sc(ReqLinuxVk *c, uint32_t rw, uint32_t rh) {
    if (!c->device) return 0;
    c->DeviceWaitIdle(c->device);
    VkSurfaceCapabilitiesKHR caps;
    if (c->GetPhysicalDeviceSurfaceCapabilitiesKHR(c->phys_dev, c->surface, &caps) != VK_SUCCESS) return 0;
    uint32_t w = caps.currentExtent.width, h = caps.currentExtent.height;
    if (w == UINT32_MAX || h == UINT32_MAX) { w = rw; h = rh; }
    if (w == 0 || h == 0) return 0;
    uint32_t fn = 0;
    c->GetPhysicalDeviceSurfaceFormatsKHR(c->phys_dev, c->surface, &fn, NULL);
    if (fn == 0) return 0;
    VkSurfaceFormatKHR fmts[32];
    if (fn > 32) fn = 32;
    c->GetPhysicalDeviceSurfaceFormatsKHR(c->phys_dev, c->surface, &fn, fmts);
    VkSurfaceFormatKHR chosen = fmts[0];
    c->swap_is_bgra = 1;
    for (uint32_t i = 0; i < fn; i++) {
        if (fmts[i].format == VK_FORMAT_B8G8R8A8_UNORM) { chosen = fmts[i]; c->swap_is_bgra = 1; break; }
    }
    if (chosen.format == VK_FORMAT_R8G8B8A8_UNORM) c->swap_is_bgra = 0;
    uint32_t wi = caps.minImageCount + 1;
    if (caps.maxImageCount > 0 && wi > caps.maxImageCount) wi = caps.maxImageCount;
    if (wi > 8) wi = 8;
    VkSwapchainKHR old_sc = c->swapchain;
    VkSwapchainCreateInfoKHR sci = {
        .sType = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR,
        .surface = c->surface, .minImageCount = wi,
        .imageFormat = chosen.format, .imageColorSpace = chosen.colorSpace,
        .imageExtent = { w, h }, .imageArrayLayers = 1,
        .imageUsage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT,
        .imageSharingMode = VK_SHARING_MODE_EXCLUSIVE,
        .preTransform = caps.currentTransform,
        .compositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR,
        .presentMode = VK_PRESENT_MODE_FIFO_KHR,
        .clipped = VK_TRUE, .oldSwapchain = old_sc
    };
    VkSwapchainKHR nsc = VK_NULL_HANDLE;
    VkResult res = c->CreateSwapchainKHR(c->device, &sci, NULL, &nsc);
    if (old_sc) c->DestroySwapchainKHR(c->device, old_sc, NULL);
    if (res != VK_SUCCESS) { c->swapchain = VK_NULL_HANDLE; return 0; }
    c->swapchain = nsc; c->swap_w = w; c->swap_h = h; c->img_count = 8;
    c->GetSwapchainImagesKHR(c->device, c->swapchain, &c->img_count, c->images);
    return lx_ensure_staging(c, (size_t)w * (size_t)h * 4);
}

static ReqLinuxVk *lx_vk_create(ReqDisplay *dpy, ReqWindow win, uint32_t w, uint32_t h) {
    ReqLinuxVk *c = (ReqLinuxVk *)calloc(1, sizeof(ReqLinuxVk));
    if (!c) return NULL;
    c->vk_so = dlopen("libvulkan.so.1", RTLD_LAZY);
    if (!c->vk_so) c->vk_so = dlopen("libvulkan.so", RTLD_LAZY);
    if (!c->vk_so) goto fail;
    c->get_inst_proc = (PFN_vkGetInstanceProcAddr)dlsym(c->vk_so, "vkGetInstanceProcAddr");
    if (!c->get_inst_proc) goto fail;
    c->CreateInstance = (PFN_vkCreateInstance)c->get_inst_proc(NULL, "vkCreateInstance");
    if (!c->CreateInstance) goto fail;

    VkApplicationInfo app = { .sType = VK_STRUCTURE_TYPE_APPLICATION_INFO, .pApplicationName = "RequiemDAW", .apiVersion = VK_API_VERSION_1_3 };
    const char *exts[] = { VK_KHR_SURFACE_EXTENSION_NAME, VK_KHR_XLIB_SURFACE_EXTENSION_NAME };
    VkInstanceCreateInfo ici = { .sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO, .pApplicationInfo = &app, .enabledExtensionCount = 2, .ppEnabledExtensionNames = exts };
    if (c->CreateInstance(&ici, NULL, &c->instance) != VK_SUCCESS) goto fail;

    LX_LOAD_INST(c, DestroyInstance);
    LX_LOAD_INST(c, EnumeratePhysicalDevices);
    LX_LOAD_INST(c, GetPhysicalDeviceProperties);
    LX_LOAD_INST(c, GetPhysicalDeviceQueueFamilyProperties);
    LX_LOAD_INST(c, GetPhysicalDeviceMemoryProperties);
    LX_LOAD_INST(c, CreateDevice);
    LX_LOAD_INST(c, GetDeviceProcAddr);
    c->CreateXlibSurfaceKHR = (PFN_reqVkCreateXlibSurfaceKHR)c->get_inst_proc(c->instance, "vkCreateXlibSurfaceKHR");
    if (!c->CreateXlibSurfaceKHR) goto fail;
    LX_LOAD_INST(c, DestroySurfaceKHR);
    LX_LOAD_INST(c, GetPhysicalDeviceSurfaceSupportKHR);
    LX_LOAD_INST(c, GetPhysicalDeviceSurfaceCapabilitiesKHR);
    LX_LOAD_INST(c, GetPhysicalDeviceSurfaceFormatsKHR);
    LX_LOAD_INST(c, GetPhysicalDeviceSurfacePresentModesKHR);

    ReqVkXlibSurfaceCreateInfoKHR srf = { .sType = VK_STRUCTURE_TYPE_XLIB_SURFACE_CREATE_INFO_KHR, .dpy = dpy, .window = win };
    if (c->CreateXlibSurfaceKHR(c->instance, &srf, NULL, &c->surface) != VK_SUCCESS) goto fail;

    uint32_t dn = 0;
    c->EnumeratePhysicalDevices(c->instance, &dn, NULL);
    if (dn == 0) goto fail;
    VkPhysicalDevice devs[16];
    if (dn > 16) dn = 16;
    c->EnumeratePhysicalDevices(c->instance, &dn, devs);
    int best = -1;
    for (uint32_t i = 0; i < dn; i++) {
        uint32_t qn = 0;
        c->GetPhysicalDeviceQueueFamilyProperties(devs[i], &qn, NULL);
        VkQueueFamilyProperties qps[32];
        if (qn > 32) qn = 32;
        c->GetPhysicalDeviceQueueFamilyProperties(devs[i], &qn, qps);
        uint32_t fq = UINT32_MAX;
        for (uint32_t q = 0; q < qn; q++) {
            VkBool32 sup = VK_FALSE;
            c->GetPhysicalDeviceSurfaceSupportKHR(devs[i], q, c->surface, &sup);
            if ((qps[q].queueFlags & VK_QUEUE_GRAPHICS_BIT) && sup) { fq = q; break; }
        }
        if (fq == UINT32_MAX) continue;
        VkPhysicalDeviceProperties props;
        c->GetPhysicalDeviceProperties(devs[i], &props);
        int sc = (props.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU) ? 100 : (props.deviceType == VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU) ? 50 : 10;
        if (sc > best) {
            best = sc; c->phys_dev = devs[i]; c->queue_family = fq;
            snprintf(c->gpu_name, sizeof(c->gpu_name), "Vulkan %u.%u · %s", VK_VERSION_MAJOR(props.apiVersion), VK_VERSION_MINOR(props.apiVersion), props.deviceName);
        }
    }
    if (!c->phys_dev) goto fail;

    float prio = 1.0f;
    VkDeviceQueueCreateInfo qci = { .sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO, .queueFamilyIndex = c->queue_family, .queueCount = 1, .pQueuePriorities = &prio };
    const char *dexts[] = { VK_KHR_SWAPCHAIN_EXTENSION_NAME };
    VkDeviceCreateInfo dci = { .sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, .queueCreateInfoCount = 1, .pQueueCreateInfos = &qci, .enabledExtensionCount = 1, .ppEnabledExtensionNames = dexts };
    if (c->CreateDevice(c->phys_dev, &dci, NULL, &c->device) != VK_SUCCESS) goto fail;

    LX_LOAD_DEV(c, DestroyDevice); LX_LOAD_DEV(c, GetDeviceQueue); LX_LOAD_DEV(c, DeviceWaitIdle);
    LX_LOAD_DEV(c, CreateSwapchainKHR); LX_LOAD_DEV(c, DestroySwapchainKHR); LX_LOAD_DEV(c, GetSwapchainImagesKHR);
    LX_LOAD_DEV(c, AcquireNextImageKHR); LX_LOAD_DEV(c, QueuePresentKHR);
    LX_LOAD_DEV(c, CreateCommandPool); LX_LOAD_DEV(c, DestroyCommandPool);
    LX_LOAD_DEV(c, AllocateCommandBuffers); LX_LOAD_DEV(c, ResetCommandBuffer);
    LX_LOAD_DEV(c, BeginCommandBuffer); LX_LOAD_DEV(c, EndCommandBuffer);
    LX_LOAD_DEV(c, CmdPipelineBarrier); LX_LOAD_DEV(c, CmdCopyBufferToImage);
    LX_LOAD_DEV(c, QueueSubmit); LX_LOAD_DEV(c, CreateSemaphore); LX_LOAD_DEV(c, DestroySemaphore);
    LX_LOAD_DEV(c, CreateFence); LX_LOAD_DEV(c, DestroyFence); LX_LOAD_DEV(c, WaitForFences); LX_LOAD_DEV(c, ResetFences);
    LX_LOAD_DEV(c, CreateBuffer); LX_LOAD_DEV(c, DestroyBuffer); LX_LOAD_DEV(c, GetBufferMemoryRequirements);
    LX_LOAD_DEV(c, AllocateMemory); LX_LOAD_DEV(c, FreeMemory); LX_LOAD_DEV(c, BindBufferMemory);
    LX_LOAD_DEV(c, MapMemory); LX_LOAD_DEV(c, UnmapMemory);

    c->GetDeviceQueue(c->device, c->queue_family, 0, &c->queue);
    VkCommandPoolCreateInfo cpci = { .sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, .flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT, .queueFamilyIndex = c->queue_family };
    if (c->CreateCommandPool(c->device, &cpci, NULL, &c->cmd_pool) != VK_SUCCESS) goto fail;
    VkCommandBufferAllocateInfo cbai = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, .commandPool = c->cmd_pool, .level = VK_COMMAND_BUFFER_LEVEL_PRIMARY, .commandBufferCount = 1 };
    if (c->AllocateCommandBuffers(c->device, &cbai, &c->cmd_buf) != VK_SUCCESS) goto fail;
    VkSemaphoreCreateInfo smci = { .sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO };
    if (c->CreateSemaphore(c->device, &smci, NULL, &c->sem_avail) != VK_SUCCESS) goto fail;
    if (c->CreateSemaphore(c->device, &smci, NULL, &c->sem_done) != VK_SUCCESS) goto fail;
    VkFenceCreateInfo fci = { .sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO, .flags = VK_FENCE_CREATE_SIGNALED_BIT };
    if (c->CreateFence(c->device, &fci, NULL, &c->fence) != VK_SUCCESS) goto fail;
    if (!lx_recreate_sc(c, w, h)) goto fail;
    return c;
fail:
    if (c) {
        if (c->device) {
            if (c->DeviceWaitIdle) c->DeviceWaitIdle(c->device);
            lx_destroy_staging(c);
            if (c->swapchain && c->DestroySwapchainKHR) c->DestroySwapchainKHR(c->device, c->swapchain, NULL);
            if (c->fence && c->DestroyFence) c->DestroyFence(c->device, c->fence, NULL);
            if (c->sem_avail && c->DestroySemaphore) c->DestroySemaphore(c->device, c->sem_avail, NULL);
            if (c->sem_done && c->DestroySemaphore) c->DestroySemaphore(c->device, c->sem_done, NULL);
            if (c->cmd_pool && c->DestroyCommandPool) c->DestroyCommandPool(c->device, c->cmd_pool, NULL);
            if (c->DestroyDevice) c->DestroyDevice(c->device, NULL);
        }
        if (c->surface && c->DestroySurfaceKHR) c->DestroySurfaceKHR(c->instance, c->surface, NULL);
        if (c->instance && c->DestroyInstance) c->DestroyInstance(c->instance, NULL);
        if (c->vk_so) dlclose(c->vk_so);
        free(c);
    }
    return NULL;
}

static void lx_vk_destroy(ReqLinuxVk *c) {
    if (!c) return;
    if (c->device) {
        c->DeviceWaitIdle(c->device);
        lx_destroy_staging(c);
        if (c->swapchain) c->DestroySwapchainKHR(c->device, c->swapchain, NULL);
        if (c->fence) c->DestroyFence(c->device, c->fence, NULL);
        if (c->sem_avail) c->DestroySemaphore(c->device, c->sem_avail, NULL);
        if (c->sem_done) c->DestroySemaphore(c->device, c->sem_done, NULL);
        if (c->cmd_pool) c->DestroyCommandPool(c->device, c->cmd_pool, NULL);
        c->DestroyDevice(c->device, NULL);
    }
    if (c->surface) c->DestroySurfaceKHR(c->instance, c->surface, NULL);
    if (c->instance) c->DestroyInstance(c->instance, NULL);
    if (c->vk_so) dlclose(c->vk_so);
    free(c);
}

static int lx_vk_present(ReqLinuxVk *c, const uint8_t *bgra, uint32_t w, uint32_t h) {
    if (!c || !bgra || w == 0 || h == 0) return 0;
    if (!c->swapchain || c->swap_w != w || c->swap_h != h) {
        if (!lx_recreate_sc(c, w, h)) return 0;
    }
    c->WaitForFences(c->device, 1, &c->fence, VK_TRUE, UINT64_MAX);
    uint32_t idx = 0;
    VkResult ar = c->AcquireNextImageKHR(c->device, c->swapchain, UINT64_MAX, c->sem_avail, VK_NULL_HANDLE, &idx);
    if (ar == VK_ERROR_OUT_OF_DATE_KHR || ar == VK_SUBOPTIMAL_KHR) {
        if (!lx_recreate_sc(c, w, h)) return 0;
        ar = c->AcquireNextImageKHR(c->device, c->swapchain, UINT64_MAX, c->sem_avail, VK_NULL_HANDLE, &idx);
        if (ar != VK_SUCCESS && ar != VK_SUBOPTIMAL_KHR) return 0;
    } else if (ar != VK_SUCCESS) return 0;

    uint32_t cw = w < c->swap_w ? w : c->swap_w;
    uint32_t ch = h < c->swap_h ? h : c->swap_h;
    if (!lx_ensure_staging(c, (size_t)c->swap_w * (size_t)c->swap_h * 4)) return 0;
    uint8_t *dst = (uint8_t *)c->staging_ptr;
    if (c->swap_is_bgra && cw == c->swap_w && ch == c->swap_h) {
        memcpy(dst, bgra, (size_t)cw * (size_t)ch * 4);
    } else {
        for (uint32_t y = 0; y < ch; y++) {
            const uint8_t *s = bgra + (size_t)y * w * 4;
            uint8_t *d = dst + (size_t)y * c->swap_w * 4;
            if (c->swap_is_bgra) memcpy(d, s, (size_t)cw * 4);
            else for (uint32_t x = 0; x < cw; x++) { d[x*4+0]=s[x*4+2]; d[x*4+1]=s[x*4+1]; d[x*4+2]=s[x*4+0]; d[x*4+3]=255; }
        }
    }
    c->ResetFences(c->device, 1, &c->fence);
    c->ResetCommandBuffer(c->cmd_buf, 0);
    VkCommandBufferBeginInfo bi = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO, .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT };
    c->BeginCommandBuffer(c->cmd_buf, &bi);
    VkImageMemoryBarrier b1 = {
        .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
        .dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT,
        .oldLayout = VK_IMAGE_LAYOUT_UNDEFINED, .newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
        .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
        .image = c->images[idx],
        .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 }
    };
    c->CmdPipelineBarrier(c->cmd_buf, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, NULL, 0, NULL, 1, &b1);
    VkBufferImageCopy reg = { .bufferRowLength = c->swap_w, .bufferImageHeight = c->swap_h, .imageSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 }, .imageExtent = { cw, ch, 1 } };
    c->CmdCopyBufferToImage(c->cmd_buf, c->staging_buf, c->images[idx], VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &reg);
    VkImageMemoryBarrier b2 = b1;
    b2.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT; b2.dstAccessMask = 0;
    b2.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL; b2.newLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
    c->CmdPipelineBarrier(c->cmd_buf, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, 0, 0, NULL, 0, NULL, 1, &b2);
    c->EndCommandBuffer(c->cmd_buf);
    VkPipelineStageFlags ws = VK_PIPELINE_STAGE_TRANSFER_BIT;
    VkSubmitInfo si = { .sType = VK_STRUCTURE_TYPE_SUBMIT_INFO, .waitSemaphoreCount = 1, .pWaitSemaphores = &c->sem_avail, .pWaitDstStageMask = &ws, .commandBufferCount = 1, .pCommandBuffers = &c->cmd_buf, .signalSemaphoreCount = 1, .pSignalSemaphores = &c->sem_done };
    if (c->QueueSubmit(c->queue, 1, &si, c->fence) != VK_SUCCESS) return 0;
    VkPresentInfoKHR pi = { .sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR, .waitSemaphoreCount = 1, .pWaitSemaphores = &c->sem_done, .swapchainCount = 1, .pSwapchains = &c->swapchain, .pImageIndices = &idx };
    VkResult pr = c->QueuePresentKHR(c->queue, &pi);
    return (pr == VK_SUCCESS || pr == VK_SUBOPTIMAL_KHR) ? 1 : 0;
}

uint64_t req_ui_open(uint32_t w_pt, uint32_t h_pt, const uint8_t *title, size_t title_len, int32_t maximized) {
    (void)maximized;
    memset(&g_lx, 0, sizeof(g_lx));
    g_lx.x11_so = dlopen("libX11.so.6", RTLD_LAZY);
    if (!g_lx.x11_so) g_lx.x11_so = dlopen("libX11.so", RTLD_LAZY);
    if (!g_lx.x11_so) return 0uLL;
    g_lx.XOpenDisplay = (pfn_XOpenDisplay)dlsym(g_lx.x11_so, "XOpenDisplay");
    g_lx.XCloseDisplay = (pfn_XCloseDisplay)dlsym(g_lx.x11_so, "XCloseDisplay");
    g_lx.XDefaultScreen = (pfn_XDefaultScreen)dlsym(g_lx.x11_so, "XDefaultScreen");
    g_lx.XRootWindow = (pfn_XRootWindow)dlsym(g_lx.x11_so, "XRootWindow");
    g_lx.XCreateSimpleWindow = (pfn_XCreateSimpleWindow)dlsym(g_lx.x11_so, "XCreateSimpleWindow");
    g_lx.XDestroyWindow = (pfn_XDestroyWindow)dlsym(g_lx.x11_so, "XDestroyWindow");
    g_lx.XMapWindow = (pfn_XMapWindow)dlsym(g_lx.x11_so, "XMapWindow");
    g_lx.XStoreName = (pfn_XStoreName)dlsym(g_lx.x11_so, "XStoreName");
    g_lx.XSelectInput = (pfn_XSelectInput)dlsym(g_lx.x11_so, "XSelectInput");
    g_lx.XPending = (pfn_XPending)dlsym(g_lx.x11_so, "XPending");
    g_lx.XNextEvent = (pfn_XNextEvent)dlsym(g_lx.x11_so, "XNextEvent");
    g_lx.XFlush = (pfn_XFlush)dlsym(g_lx.x11_so, "XFlush");
    g_lx.XConnectionNumber = (pfn_XConnectionNumber)dlsym(g_lx.x11_so, "XConnectionNumber");
    g_lx.XInternAtom = (pfn_XInternAtom)dlsym(g_lx.x11_so, "XInternAtom");
    g_lx.XSetWMProtocols = (pfn_XSetWMProtocols)dlsym(g_lx.x11_so, "XSetWMProtocols");
    g_lx.XLookupString = (pfn_XLookupString)dlsym(g_lx.x11_so, "XLookupString");
    if (!g_lx.XOpenDisplay || !g_lx.XCreateSimpleWindow) return 0uLL;

    g_lx.dpy = g_lx.XOpenDisplay(NULL);
    if (!g_lx.dpy) return 0uLL;
    int scr = g_lx.XDefaultScreen(g_lx.dpy);
    ReqWindow root = g_lx.XRootWindow(g_lx.dpy, scr);
    int w = (int)(w_pt > 320 ? w_pt : 1520);
    int h = (int)(h_pt > 240 ? h_pt : 920);
    g_lx.win = g_lx.XCreateSimpleWindow(g_lx.dpy, root, 0, 0, (unsigned)w, (unsigned)h, 0, 0, 0x0A0B0F);
    if (!g_lx.win) return 0uLL;
    char tbuf[256];
    size_t tn = title && title_len > 0 ? (title_len < 255 ? title_len : 255) : 0;
    if (tn > 0) { memcpy(tbuf, title, tn); tbuf[tn] = '\0'; } else strcpy(tbuf, "REQUIEM — Obsidian Studio DAW (Vulkan)");
    g_lx.XStoreName(g_lx.dpy, g_lx.win, tbuf);
    // KeyPress|ButtonPress|ButtonRelease|PointerMotion|StructureNotify|FocusChange
    g_lx.XSelectInput(g_lx.dpy, g_lx.win, (1L<<0)|(1L<<2)|(1L<<3)|(1L<<6)|(1L<<17)|(1L<<21));
    g_lx.wm_delete = g_lx.XInternAtom(g_lx.dpy, "WM_DELETE_WINDOW", 0);
    g_lx.XSetWMProtocols(g_lx.dpy, g_lx.win, &g_lx.wm_delete, 1);
    g_lx.XMapWindow(g_lx.dpy, g_lx.win);
    g_lx.XFlush(g_lx.dpy);

    g_lx.fb_w = w; g_lx.fb_h = h;
    g_lx.fb = (uint8_t *)calloc((size_t)w * (size_t)h * 4u, 1);
    g_lx.vk = lx_vk_create(g_lx.dpy, g_lx.win, (uint32_t)w, (uint32_t)h);
    return 1uLL;
}

void req_ui_close(uint64_t handle) {
    if (handle == 0uLL) return;
    if (g_lx.vk) { lx_vk_destroy(g_lx.vk); g_lx.vk = NULL; }
    if (g_lx.fb) { free(g_lx.fb); g_lx.fb = NULL; }
    if (g_lx.dpy && g_lx.win && g_lx.XDestroyWindow) g_lx.XDestroyWindow(g_lx.dpy, g_lx.win);
    if (g_lx.dpy && g_lx.XCloseDisplay) g_lx.XCloseDisplay(g_lx.dpy);
    if (g_lx.x11_so) dlclose(g_lx.x11_so);
    memset(&g_lx, 0, sizeof(g_lx));
}

uint64_t req_ui_poll(uint64_t handle, uint32_t wait_ms, ReqHostEvent *ev_buf, size_t ev_cap) {
    if (handle == 0uLL || !g_lx.dpy || !ev_buf || ev_cap == 0) return 0uLL;
    if (g_lx.XPending(g_lx.dpy) == 0 && wait_ms > 0u) {
        struct pollfd pfd = { .fd = g_lx.XConnectionNumber(g_lx.dpy), .events = POLLIN };
        poll(&pfd, 1, (int)(wait_ms > 100u ? 100u : wait_ms));
    }
    uint64_t n = 0uLL;
    while (g_lx.XPending(g_lx.dpy) > 0 && n < ev_cap) {
        ReqXEvent xe;
        g_lx.XNextEvent(g_lx.dpy, &xe);
        uint64_t ts = lx_now_ns();
        if (xe.type == 33 && (ReqAtom)xe.xclient.data.l[0] == g_lx.wm_delete) {
            g_lx.closed = 1;
            ev_buf[n++] = (ReqHostEvent){ REQ_EV_QUIT, 0u, 0, 0, ts };
        } else if (xe.type == 22) { // ConfigureNotify
            if (xe.xconfigure.width > 0 && xe.xconfigure.height > 0 &&
                (xe.xconfigure.width != g_lx.fb_w || xe.xconfigure.height != g_lx.fb_h)) {
                g_lx.fb_w = xe.xconfigure.width; g_lx.fb_h = xe.xconfigure.height;
                free(g_lx.fb);
                g_lx.fb = (uint8_t *)calloc((size_t)g_lx.fb_w * (size_t)g_lx.fb_h * 4u, 1);
                ev_buf[n++] = (ReqHostEvent){ REQ_EV_RESIZE, 0u, g_lx.fb_w * 16, g_lx.fb_h * 16, ts };
            }
        } else if (xe.type == 6) { // MotionNotify
            ev_buf[n++] = (ReqHostEvent){ REQ_EV_MOVE, 0u, xe.xmotion.x * 16, xe.xmotion.y * 16, ts };
        } else if (xe.type == 4 || xe.type == 5) { // ButtonPress/Release
            if (xe.type == 4 && (xe.xbutton.button == 4 || xe.xbutton.button == 5)) {
                int32_t b16 = (xe.xbutton.button == 4) ? (48 * 16) : (-48 * 16);
                ev_buf[n++] = (ReqHostEvent){ REQ_EV_SCROLL, 0u, 0, b16, ts };
            } else if (xe.xbutton.button >= 1 && xe.xbutton.button <= 3) {
                uint32_t btn = (xe.xbutton.button == 3) ? 1u : (xe.xbutton.button == 2 ? 2u : 0u);
                ev_buf[n++] = (ReqHostEvent){ xe.type == 4 ? REQ_EV_DOWN : REQ_EV_UP, btn << REQ_BUTTON_SHIFT, xe.xbutton.x * 16, xe.xbutton.y * 16, ts };
            }
        } else if (xe.type == 2) { // KeyPress
            uint32_t mods = 0u;
            if (xe.xkey.state & 4u) mods |= REQ_MOD_CMD;
            if (xe.xkey.state & 1u) mods |= REQ_MOD_SHIFT;
            if (xe.xkey.state & 8u) mods |= REQ_MOD_OPT;
            char ch[8] = {0};
            unsigned long ks = 0;
            int cn = g_lx.XLookupString ? g_lx.XLookupString(&xe.xkey, ch, 7, &ks, NULL) : 0;
            int32_t k = 0;
            if (ks == 0xFF09) k = REQ_KEY_TAB;
            else if (ks == 0xFF0D) k = REQ_KEY_ENTER;
            else if (ks == 0xFF1B) k = REQ_KEY_ESCAPE;
            else if (ks == 0xFF08) k = REQ_KEY_BACKSPACE;
            else if (ks == 0xFFFF) k = REQ_KEY_DELETE;
            else if (ks == 0xFF52) k = REQ_KEY_UP;
            else if (ks == 0xFF54) k = REQ_KEY_DOWN;
            else if (ks == 0xFF51) k = REQ_KEY_LEFT;
            else if (ks == 0xFF53) k = REQ_KEY_RIGHT;
            else if (ks == 0x0020) k = REQ_KEY_SPACE;
            else if (ks >= 32 && ks < 127) k = (int32_t)ks;
            if (k != 0) ev_buf[n++] = (ReqHostEvent){ REQ_EV_KEY, mods, k, (int32_t)ks, ts };
            if (cn > 0 && (unsigned char)ch[0] >= 32 && (unsigned char)ch[0] != 127 && (mods & REQ_MOD_CTRL) == 0 && n < ev_cap) {
                ev_buf[n++] = (ReqHostEvent){ REQ_EV_TEXT, mods, (int32_t)(unsigned char)ch[0], (int32_t)(unsigned char)ch[0], ts };
            }
        }
    }
    return n;
}

// Compact 5x7 ASCII bitmap font (0x20..0x7E) for zero-dependency Linux X11+Vulkan text rendering
static const uint8_t g_lx_font5x7[95][5] = {
    {0x00,0x00,0x00,0x00,0x00}, {0x00,0x00,0x5F,0x00,0x00}, {0x00,0x07,0x00,0x07,0x00}, {0x14,0x7F,0x14,0x7F,0x14},
    {0x24,0x2A,0x7F,0x2A,0x12}, {0x23,0x13,0x08,0x64,0x62}, {0x36,0x49,0x55,0x22,0x50}, {0x00,0x05,0x03,0x00,0x00},
    {0x00,0x1C,0x22,0x41,0x00}, {0x00,0x41,0x22,0x1C,0x00}, {0x14,0x08,0x3E,0x08,0x14}, {0x08,0x08,0x3E,0x08,0x08},
    {0x00,0x50,0x30,0x00,0x00}, {0x08,0x08,0x08,0x08,0x08}, {0x00,0x60,0x60,0x00,0x00}, {0x20,0x10,0x08,0x04,0x02},
    {0x3E,0x51,0x49,0x45,0x3E}, {0x00,0x42,0x7F,0x40,0x00}, {0x42,0x61,0x51,0x49,0x46}, {0x21,0x41,0x45,0x4B,0x31},
    {0x18,0x14,0x12,0x7F,0x10}, {0x27,0x45,0x45,0x45,0x39}, {0x3C,0x4A,0x49,0x49,0x30}, {0x01,0x71,0x09,0x05,0x03},
    {0x36,0x49,0x49,0x49,0x36}, {0x06,0x49,0x49,0x29,0x1E}, {0x00,0x36,0x36,0x00,0x00}, {0x00,0x56,0x36,0x00,0x00},
    {0x08,0x14,0x22,0x41,0x00}, {0x14,0x14,0x14,0x14,0x14}, {0x00,0x41,0x22,0x14,0x08}, {0x02,0x01,0x51,0x09,0x06},
    {0x32,0x49,0x79,0x41,0x3E}, {0x7E,0x11,0x11,0x11,0x7E}, {0x7F,0x49,0x49,0x49,0x36}, {0x3E,0x41,0x41,0x41,0x22},
    {0x7F,0x41,0x41,0x22,0x1C}, {0x7F,0x49,0x49,0x49,0x41}, {0x7F,0x09,0x09,0x09,0x01}, {0x3E,0x41,0x49,0x49,0x7A},
    {0x7F,0x08,0x08,0x08,0x7F}, {0x00,0x41,0x7F,0x41,0x00}, {0x20,0x40,0x41,0x3F,0x01}, {0x7F,0x08,0x14,0x22,0x41},
    {0x7F,0x40,0x40,0x40,0x40}, {0x7F,0x02,0x0C,0x02,0x7F}, {0x7F,0x04,0x08,0x10,0x7F}, {0x3E,0x41,0x41,0x41,0x3E},
    {0x7F,0x09,0x09,0x09,0x06}, {0x3E,0x41,0x51,0x21,0x5E}, {0x7F,0x09,0x19,0x29,0x46}, {0x46,0x49,0x49,0x49,0x31},
    {0x01,0x01,0x7F,0x01,0x01}, {0x3F,0x40,0x40,0x40,0x3F}, {0x1F,0x20,0x40,0x20,0x1F}, {0x3F,0x40,0x38,0x40,0x3F},
    {0x63,0x14,0x08,0x14,0x63}, {0x07,0x08,0x70,0x08,0x07}, {0x61,0x51,0x49,0x45,0x43}, {0x00,0x7F,0x41,0x41,0x00},
    {0x02,0x04,0x08,0x10,0x20}, {0x00,0x41,0x41,0x7F,0x00}, {0x04,0x02,0x01,0x02,0x04}, {0x40,0x40,0x40,0x40,0x40},
    {0x00,0x01,0x02,0x04,0x00}, {0x20,0x54,0x54,0x54,0x78}, {0x7F,0x48,0x44,0x44,0x38}, {0x38,0x44,0x44,0x44,0x20},
    {0x38,0x44,0x44,0x48,0x7F}, {0x38,0x54,0x54,0x54,0x18}, {0x08,0x7E,0x09,0x01,0x02}, {0x0C,0x52,0x52,0x52,0x3E},
    {0x7F,0x08,0x04,0x04,0x78}, {0x00,0x44,0x7D,0x40,0x00}, {0x20,0x40,0x44,0x3D,0x00}, {0x7F,0x10,0x28,0x44,0x00},
    {0x00,0x41,0x7F,0x40,0x00}, {0x7C,0x04,0x18,0x04,0x78}, {0x7C,0x08,0x04,0x04,0x78}, {0x38,0x44,0x44,0x44,0x38},
    {0x7C,0x14,0x14,0x14,0x08}, {0x08,0x14,0x14,0x18,0x7C}, {0x7C,0x08,0x04,0x04,0x08}, {0x48,0x54,0x54,0x54,0x20},
    {0x04,0x3F,0x44,0x40,0x20}, {0x3C,0x40,0x40,0x20,0x7C}, {0x1C,0x20,0x40,0x20,0x1C}, {0x3C,0x40,0x30,0x40,0x3C},
    {0x44,0x28,0x10,0x28,0x44}, {0x0C,0x50,0x50,0x50,0x3C}, {0x44,0x64,0x54,0x4C,0x44}, {0x00,0x08,0x36,0x41,0x00},
    {0x00,0x00,0x7F,0x00,0x00}, {0x00,0x41,0x36,0x08,0x00}, {0x10,0x08,0x08,0x10,0x08},
};

static void lx_draw_text_run(
    void *ctx,
    const ReqTextRun *r,
    const uint8_t *text, size_t text_len,
    const ReqClipRect *clips, size_t clip_n,
    float scale
) {
    (void)ctx;
    if (!g_lx.fb || !text || r->byte_len == 0u || r->rgba[3] == 0u) return;
    if ((size_t)r->byte_off + (size_t)r->byte_len > text_len) return;
    ReqPixClip cl;
    if ((r->align & REQ_RUN_CLIP_IX) != 0u) {
        if (!req_resolve_clip_slot(req_f32_bits(r->clip[0]), clips, clip_n, scale, g_lx.fb_w, g_lx.fb_h, &cl)) return;
    } else {
        if (!req_resolve_clip_aabb(r->clip, scale, g_lx.fb_w, g_lx.fb_h, &cl)) return;
    }
    float size_pt = (float)r->size_milli / 64.0f;
    if (!(size_pt > 0.5f)) size_pt = 11.0f;
    int sc = (int)(size_pt * scale / 7.5f + 0.5f);
    if (sc < 1) sc = 1;
    if (sc > 4) sc = 4;
    int adv = 6 * sc;
    int glyph_h = 7 * sc;
    int total_w = (int)r->byte_len * adv;
    int x = (int)((r->rect[0] + r->shift[0]) * scale);
    int y = (int)((r->rect[1] + r->shift[1]) * scale + (r->rect[3] * scale - (float)glyph_h) * 0.5f);
    uint8_t ha = r->align & 3u;
    if (ha == 1u) x += ((int)(r->rect[2] * scale) - total_w) / 2;
    else if (ha == 2u) x += (int)(r->rect[2] * scale) - total_w;

    for (uint32_t i = 0; i < r->byte_len; i++) {
        uint8_t ch = text[r->byte_off + i];
        if (ch >= 32u && ch <= 126u) {
            const uint8_t *cols = g_lx_font5x7[ch - 32u];
            for (int cx = 0; cx < 5; cx++) {
                uint8_t bits = cols[cx];
                for (int cy = 0; cy < 7; cy++) {
                    if ((bits & (1u << cy)) == 0u) continue;
                    for (int sy = 0; sy < sc; sy++) {
                        int py = y + cy * sc + sy;
                        if (py < cl.y0 || py >= cl.y1) continue;
                        for (int sx = 0; sx < sc; sx++) {
                            int px = x + cx * sc + sx;
                            if (px < cl.x0 || px >= cl.x1) continue;
                            req_blend_bgra(g_lx.fb + ((size_t)py * (size_t)g_lx.fb_w + (size_t)px) * 4u, r->rgba[0], r->rgba[1], r->rgba[2], r->rgba[3]);
                        }
                    }
                }
            }
        }
        x += adv;
    }
}

uint32_t req_ui_present(
    uint64_t handle,
    const ReqQuadInst *quads, size_t qn,
    const ReqTriInst *tris, size_t tn,
    const ReqStrokeInst *strokes, size_t sn,
    const ReqTextRun *runs, size_t rn,
    const ReqClipRect *clips, size_t cn,
    const uint8_t *text, size_t text_len
) {
    if (handle == 0uLL || !g_lx.fb || g_lx.closed) return 0u;
    req_raster_frame(g_lx.fb, g_lx.fb_w, g_lx.fb_h, 1.0f, quads, qn, tris, tn, strokes, sn, runs, rn, clips, cn, text, text_len, lx_draw_text_run, NULL);
    if (g_lx.vk) return (uint32_t)lx_vk_present(g_lx.vk, g_lx.fb, (uint32_t)g_lx.fb_w, (uint32_t)g_lx.fb_h);
    return 1u;
}

int32_t req_ui_gpu_name(uint64_t handle, uint8_t *out, size_t out_cap) {
    if (!out || out_cap == 0) return 0;
    const char *s = (handle != 0uLL && g_lx.vk && g_lx.vk->gpu_name[0]) ? g_lx.vk->gpu_name : "Vulkan (Linux)";
    size_t n = strlen(s); if (n > out_cap) n = out_cap;
    memcpy(out, s, n);
    return (int32_t)n;
}
float req_ui_scale(uint64_t handle) { (void)handle; return 1.0f; }
void req_ui_size_pt(uint64_t handle, float *out_wh, size_t out_cap) {
    (void)handle;
    if (!out_wh || out_cap < 2) return;
    out_wh[0] = g_lx.fb_w > 0 ? (float)g_lx.fb_w : 1520.0f;
    out_wh[1] = g_lx.fb_h > 0 ? (float)g_lx.fb_h : 920.0f;
}
void req_ui_toggle_fullscreen(uint64_t handle) { (void)handle; }
int32_t req_ui_clipboard_get(uint8_t *out, size_t out_cap) { (void)out; (void)out_cap; return 0; }
void req_ui_clipboard_set(const uint8_t *txt, size_t txt_len) { (void)txt; (void)txt_len; }
int32_t req_ui_save_bmp(uint64_t handle, const uint8_t *path, size_t path_len) { (void)handle; (void)path; (void)path_len; return 0; }
#else
// Non-Linux Unix (macOS) headless stubs
uint64_t req_ui_open(uint32_t w, uint32_t h, const uint8_t *t, size_t tl, int32_t m) { (void)w;(void)h;(void)t;(void)tl;(void)m; return 0uLL; }
void req_ui_close(uint64_t handle) { (void)handle; }
uint64_t req_ui_poll(uint64_t h, uint32_t w, ReqHostEvent *e, size_t c) { (void)h;(void)w;(void)e;(void)c; return 0uLL; }
uint32_t req_ui_present(uint64_t h, const ReqQuadInst *q, size_t qn, const ReqTriInst *t, size_t tn, const ReqStrokeInst *s, size_t sn, const ReqTextRun *r, size_t rn, const ReqClipRect *cl, size_t cn, const uint8_t *tx, size_t tl) { (void)h;(void)q;(void)qn;(void)t;(void)tn;(void)s;(void)sn;(void)r;(void)rn;(void)cl;(void)cn;(void)tx;(void)tl; return 0u; }
int32_t req_ui_gpu_name(uint64_t h, uint8_t *o, size_t c) { (void)h;(void)o;(void)c; return 0; }
float req_ui_scale(uint64_t h) { (void)h; return 1.0f; }
void req_ui_size_pt(uint64_t h, float *o, size_t c) { (void)h; if(o&&c>=2){o[0]=1520.0f;o[1]=920.0f;} }
void req_ui_toggle_fullscreen(uint64_t h) { (void)h; }
int32_t req_ui_clipboard_get(uint8_t *o, size_t c) { (void)o;(void)c; return 0; }
void req_ui_clipboard_set(const uint8_t *t, size_t l) { (void)t;(void)l; }
int32_t req_ui_save_bmp(uint64_t h, const uint8_t *p, size_t l) { (void)h;(void)p;(void)l; return 0; }
#endif
