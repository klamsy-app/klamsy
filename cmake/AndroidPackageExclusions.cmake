# Shared exclusion rules for android-package assemble and its BYPRODUCTS list.
# Paths are relative to android/, with forward slashes. Anchored so
# assets/packaged-extra is kept; AndroidManifest.xml is supplied separately.

function(klamsy_android_package_is_excluded out_var rel)
    string(TOLOWER "${rel}" _rel_lc)
    if(_rel_lc MATCHES "^androidmanifest\\.xml$")
        set(${out_var} TRUE PARENT_SCOPE)
        return()
    endif()
    if(rel MATCHES "^assets/pack/" OR _rel_lc MATCHES "^assets/pack/")
        set(${out_var} TRUE PARENT_SCOPE)
        return()
    endif()
    set(${out_var} FALSE PARENT_SCOPE)
endfunction()
