#![cfg_attr(not(debug_assertions), windows_subsystem = "windows")]

use std::path::PathBuf;
use std::process::Command;

fn dupcheck_bin() -> PathBuf {
    let exe = if cfg!(windows) { "dupcheck.exe" } else { "dupcheck" };
    if let Ok(cur) = std::env::current_exe() {
        if let Some(dir) = cur.parent() {
            let beside = dir.join(exe);
            if beside.exists() {
                return beside;
            }
            let in_bin = dir.join("bin").join(exe);
            if in_bin.exists() {
                return in_bin;
            }
        }
    }
    PathBuf::from(exe)
}

#[tauri::command]
async fn scan_duplicates(zip_path: String, dir_path: String) -> Result<String, String> {
    let bin = dupcheck_bin();
    let out = tauri::async_runtime::spawn_blocking(move || {
        Command::new(&bin)
            .args(["--zip", &zip_path, "--dir", &dir_path, "--json"])
            .output()
            .map_err(|e| format!("Failed to run {}: {}", bin.display(), e))
    })
    .await
    .map_err(|e| e.to_string())??;

    if !out.status.success() {
        let stderr = String::from_utf8_lossy(&out.stderr);
        return Err(stderr.trim().to_string());
    }
    Ok(String::from_utf8_lossy(&out.stdout).to_string())
}

fn main() {
    tauri::Builder::default()
        .invoke_handler(tauri::generate_handler![scan_duplicates])
        .run(tauri::generate_context!())
        .expect("error while running tauri application");
}
