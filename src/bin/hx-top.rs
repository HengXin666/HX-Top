fn main() {
    let args: Vec<String> = std::env::args().collect();
    if let Some(code) = hx_top::hx::cli::try_run(&args) {
        std::process::exit(code);
    }
    hx_top::gui::main();
}
