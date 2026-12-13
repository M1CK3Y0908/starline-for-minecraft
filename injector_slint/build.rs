fn main() {
    slint_build::compile("ui/appwindow.slint").unwrap();

    cc::Build::new()
        .cpp(true)
        .file("native/starline_native.cpp")
        .flag_if_supported("/std:c++17")
        .flag_if_supported("/utf-8")
        .flag_if_supported("/EHsc")
        .compile("starline_native");

    println!("cargo:rustc-link-lib=winhttp");
    println!("cargo:rustc-link-lib=crypt32");
    println!("cargo:rustc-link-lib=advapi32");
    println!("cargo:rustc-link-lib=psapi");
    println!("cargo:rustc-link-lib=user32");
    println!("cargo:rustc-link-lib=dwmapi");
}
