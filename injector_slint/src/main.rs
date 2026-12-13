#![windows_subsystem = "windows"]

use std::ffi::{CStr, CString};
use std::os::raw::{c_char, c_int, c_uchar, c_ulong};
use std::rc::Rc;
use std::sync::atomic::{AtomicBool, AtomicU32, Ordering};
use std::sync::{Arc, Mutex};
use std::time::Duration;

use chrono::{Local, NaiveDateTime};
use slint::{Image, ModelRc, Rgba8Pixel, SharedPixelBuffer, SharedString, VecModel};

slint::include_modules!();

// -------------------------------------------------------------
// FFI C++ 原生模块接口定义
// -------------------------------------------------------------
extern "C" {
    fn starline_native_get_hwid(out_buf: *mut c_char, max_len: c_int) -> bool;
    fn starline_native_apply_backdrop();
    fn starline_native_start_drag();
    fn starline_native_minimize();
    fn starline_native_toggle_maximize() -> bool;
    fn starline_native_begin_resize(edge_mask: c_int);
    fn starline_native_update_resize();
    fn starline_native_end_resize();

    fn starline_native_save_token(token: *const c_char) -> bool;
    fn starline_native_load_token(out_buf: *mut c_char, max_len: c_int) -> bool;
    fn starline_native_clear_token();
    fn starline_native_encode_token(user: *const c_char, pass: *const c_char, out_buf: *mut c_char, max_len: c_int) -> bool;
    fn starline_native_decode_token(token: *const c_char, out_user: *mut c_char, max_u: c_int, out_pass: *mut c_char, max_p: c_int) -> bool;

    fn starline_native_handshake(out_status: *mut c_char, max_st: c_int,
                               out_version: *mut c_char, max_ver: c_int,
                               out_supported: *mut c_char, max_sp: c_int,
                               out_changelog: *mut c_char, max_cl: c_int) -> bool;

    fn starline_native_fetch_avatar(username: *const c_char, out_buf: *mut c_uchar, max_len: c_int) -> c_int;

    fn starline_native_auth(username: *const c_char, password: *const c_char, hwid: *const c_char,
                          out_session: *mut c_char, max_s: c_int,
                          out_role: *mut c_char, max_r: c_int,
                          out_expires: *mut c_char, max_e: c_int,
                          out_err: *mut c_char, max_err: c_int) -> bool;

    fn starline_native_register(username: *const c_char, password: *const c_char,
                              out_err: *mut c_char, max_err: c_int) -> bool;

    fn starline_native_card_activate(session_token: *const c_char, card_key: *const c_char,
                                   out_expires: *mut c_char, max_e: c_int,
                                   out_err: *mut c_char, max_err: c_int) -> bool;

    fn starline_native_change_password(session_token: *const c_char, old_pass: *const c_char, new_pass: *const c_char,
                                     out_err: *mut c_char, max_err: c_int) -> bool;

    fn starline_native_find_minecraft(out_name: *mut c_char, max_n: c_int) -> c_ulong;

    fn starline_native_download_and_inject(pid: c_ulong, session_token: *const c_char, username: *const c_char,
                                        cb: extern "C" fn(percent: c_int, status: *const c_char),
                                        out_err: *mut c_char, max_err: c_int) -> bool;

    fn starline_native_heartbeat(session_token: *const c_char, ingame_name: *const c_char,
                               out_expires: *mut c_char, max_e: c_int,
                               out_synced_users: *mut c_char, max_u: c_int,
                               out_err: *mut c_char, max_err: c_int) -> bool;
}

static GLOBAL_PROGRESS: AtomicU32 = AtomicU32::new(0);
static GLOBAL_INJECTING: AtomicBool = AtomicBool::new(false);
static GLOBAL_INJECTED: AtomicBool = AtomicBool::new(false);

extern "C" fn progress_trampoline(percent: c_int, _status: *const c_char) {
    GLOBAL_PROGRESS.store(percent as u32, Ordering::SeqCst);
}

fn get_local_hwid() -> String {
    let mut buf = vec![0 as c_char; 128];
    unsafe {
        if starline_native_get_hwid(buf.as_mut_ptr(), 128) {
            return CStr::from_ptr(buf.as_ptr()).to_string_lossy().to_string();
        }
    }
    "UNKNOWN_HWID".to_string()
}

fn get_timestamp() -> String {
    Local::now().format("%H:%M:%S").to_string()
}

/// 将到期时间字符串转换为“剩余时长”文本和是否有效
fn format_remaining_time(expires_str: &str) -> (String, bool) {
    let trimmed = expires_str.trim();
    if trimmed.is_empty() {
        return ("未激活".to_string(), false);
    }
    let Ok(expiry) = NaiveDateTime::parse_from_str(trimmed, "%Y-%m-%d %H:%M:%S") else {
        return (trimmed.to_string(), true);
    };
    let now = Local::now().naive_local();
    let diff = expiry.signed_duration_since(now);
    if diff.num_seconds() <= 0 {
        return ("已过期".to_string(), false);
    }
    let total_mins = diff.num_minutes();
    let days = total_mins / (60 * 24);
    let hours = (total_mins % (60 * 24)) / 60;
    let mins = total_mins % 60;

    if days > 0 {
        (format!("{} 天 {} 小时", days, hours), true)
    } else if hours > 0 {
        (format!("{} 小时 {} 分", hours, mins), true)
    } else {
        (format!("{} 分钟", mins.max(1)), true)
    }
}

/// 从后端头像接口拉取 PNG 并转换为 Slint Image
fn fetch_avatar_image(username: &str) -> Option<Image> {
    let c_user = CString::new(username).ok()?;
    let mut buf = vec![0u8; 65536];
    let n = unsafe { starline_native_fetch_avatar(c_user.as_ptr(), buf.as_mut_ptr(), buf.len() as c_int) };
    if n <= 0 {
        return None;
    }
    buf.truncate(n as usize);
    let dyn_img = image::load_from_memory(&buf).ok()?;
    let rgba = dyn_img.to_rgba8();
    let (w, h) = rgba.dimensions();
    let pixel_buf = SharedPixelBuffer::<Rgba8Pixel>::clone_from_slice(rgba.as_raw(), w, h);
    Some(Image::from_rgba8(pixel_buf))
}

fn apply_user_state(ui: &AppWindow, username: &str, role: &str, expires: &str) {
    ui.set_current_username(username.into());
    ui.set_current_role(role.into());
    ui.set_current_expires(expires.into());

    let initial = username
        .chars()
        .next()
        .map(|c| c.to_uppercase().to_string())
        .unwrap_or_else(|| "S".to_string());
    ui.set_user_initial(initial.into());

    let (rem_text, active) = format_remaining_time(expires);
    ui.set_remaining_time_text(rem_text.into());
    ui.set_subscription_active(active);

    if let Some(img) = fetch_avatar_image(username) {
        ui.set_user_avatar(img);
        ui.set_has_avatar(true);
    } else {
        ui.set_has_avatar(false);
    }
}

fn append_log(ui: &AppWindow, tag: &str, msg: &str) {
    let line = format!("[{}] [{}] {}\n", get_timestamp(), tag, msg);
    let mut cur = ui.get_console_log().to_string();
    cur.push_str(&line);
    ui.set_console_log(cur.into());
}

fn main() -> Result<(), slint::PlatformError> {
    let ui = AppWindow::new()?;
    let ui_handle = ui.as_weak();

    let session_token = Arc::new(Mutex::new(String::new()));
    let current_username = Arc::new(Mutex::new(String::new()));
    let last_found_pid = Arc::new(Mutex::new(0u32));

    // 窗口显示后立即应用无边框圆角与深色属性
    let backdrop_timer = slint::Timer::default();
    backdrop_timer.start(slint::TimerMode::SingleShot, Duration::from_millis(80), move || {
        unsafe { starline_native_apply_backdrop(); }
    });

    // 无边框窗口控制与八方向缩放回调
    {
        ui.on_window_drag_requested(|| unsafe { starline_native_start_drag(); });
        ui.on_window_minimize_requested(|| unsafe { starline_native_minimize(); });
        let ui_weak_max = ui_handle.clone();
        ui.on_window_maximize_requested(move || {
            let maximized = unsafe { starline_native_toggle_maximize() };
            if let Some(ui) = ui_weak_max.upgrade() {
                ui.set_is_maximized(maximized);
            }
        });
        let ui_weak_close = ui_handle.clone();
        ui.on_window_close_requested(move || {
            if let Some(ui) = ui_weak_close.upgrade() {
                let _ = ui.hide();
            }
            std::process::exit(0);
        });
        ui.on_window_resize_begin(|mask| unsafe { starline_native_begin_resize(mask); });
        ui.on_window_resize_update(|| unsafe { starline_native_update_resize(); });
        ui.on_window_resize_end(|| unsafe { starline_native_end_resize(); });
    }

    // 1. 启动握手 (拉取节点状态、DLL 版本、支持版本列表与更新日志)
    {
        let mut status_buf = vec![0 as c_char; 64];
        let mut ver_buf = vec![0 as c_char; 64];
        let mut supported_buf = vec![0 as c_char; 1024];
        let mut changelog_buf = vec![0 as c_char; 4096];

        let ok = unsafe {
            starline_native_handshake(
                status_buf.as_mut_ptr(), 64,
                ver_buf.as_mut_ptr(), 64,
                supported_buf.as_mut_ptr(), 1024,
                changelog_buf.as_mut_ptr(), 4096,
            )
        };

        let status = unsafe { CStr::from_ptr(status_buf.as_ptr()).to_string_lossy().to_string() };
        ui.set_server_status(if status.is_empty() { "OFFLINE".into() } else { status.into() });

        if ok {
            let ver = unsafe { CStr::from_ptr(ver_buf.as_ptr()).to_string_lossy().to_string() };
            let sup = unsafe { CStr::from_ptr(supported_buf.as_ptr()).to_string_lossy().to_string() };
            let cl = unsafe { CStr::from_ptr(changelog_buf.as_ptr()).to_string_lossy().to_string() };

            if !ver.is_empty() {
                ui.set_dll_version(format!("v{}", ver).into());
            }
            if !sup.is_empty() {
                let items: Vec<SharedString> = sup
                    .lines()
                    .map(|l| l.trim())
                    .filter(|l| !l.is_empty())
                    .map(SharedString::from)
                    .collect();
                if !items.is_empty() {
                    let model = Rc::new(VecModel::from(items));
                    ui.set_supported_versions(ModelRc::from(model));
                }
            }
            if !cl.is_empty() {
                ui.set_changelog_text(cl.into());
            }
            append_log(&ui, "握手", "已连接服务器 154.12.90.5:8080");
        } else {
            append_log(&ui, "握手", "服务器连接失败");
        }
    }

    // 2. 尝试读取本地持久化凭据自动登录
    {
        let mut token_buf = vec![0 as c_char; 512];
        let has_token = unsafe { starline_native_load_token(token_buf.as_mut_ptr(), 512) };
        if has_token {
            let mut user_buf = vec![0 as c_char; 64];
            let mut pass_buf = vec![0 as c_char; 64];
            let decoded = unsafe {
                starline_native_decode_token(token_buf.as_ptr(), user_buf.as_mut_ptr(), 64, pass_buf.as_mut_ptr(), 64)
            };

            if decoded {
                let u_str = unsafe { CStr::from_ptr(user_buf.as_ptr()).to_string_lossy().to_string() };
                let p_str = unsafe { CStr::from_ptr(pass_buf.as_ptr()).to_string_lossy().to_string() };
                ui.set_login_user(u_str.clone().into());
                ui.set_login_pass(p_str.clone().into());

                let hwid = get_local_hwid();
                if let (Ok(c_user), Ok(c_pass), Ok(c_hwid)) = (
                    CString::new(u_str.clone()),
                    CString::new(p_str),
                    CString::new(hwid),
                ) {
                    let mut s_buf = vec![0 as c_char; 64];
                    let mut r_buf = vec![0 as c_char; 32];
                    let mut e_buf = vec![0 as c_char; 64];
                    let mut err_buf = vec![0 as c_char; 256];

                    let ok = unsafe {
                        starline_native_auth(
                            c_user.as_ptr(), c_pass.as_ptr(), c_hwid.as_ptr(),
                            s_buf.as_mut_ptr(), 64,
                            r_buf.as_mut_ptr(), 32,
                            e_buf.as_mut_ptr(), 64,
                            err_buf.as_mut_ptr(), 256,
                        )
                    };

                    if ok {
                        let sess = unsafe { CStr::from_ptr(s_buf.as_ptr()).to_string_lossy().to_string() };
                        let role = unsafe { CStr::from_ptr(r_buf.as_ptr()).to_string_lossy().to_string() };
                        let exp = unsafe { CStr::from_ptr(e_buf.as_ptr()).to_string_lossy().to_string() };

                        *session_token.lock().unwrap() = sess;
                        *current_username.lock().unwrap() = u_str.clone();

                        apply_user_state(&ui, &u_str, &role, &exp);
                        ui.set_active_view(1);
                        append_log(&ui, "登录", &format!("凭据自动登录成功: {}", u_str));
                    }
                }
            }
        }
    }

    // 回调 1: 登录
    {
        let ui_weak = ui_handle.clone();
        let session_token = session_token.clone();
        let current_username = current_username.clone();

        ui.on_login_requested(move || {
            let ui = ui_weak.unwrap();
            let u_str = ui.get_login_user().trim().to_string();
            let p_str = ui.get_login_pass().to_string();
            let remember = ui.get_remember_token();

            if u_str.is_empty() || p_str.is_empty() {
                ui.set_auth_msg_is_error(true);
                ui.set_auth_msg("请输入用户名和密码".into());
                return;
            }

            let hwid = get_local_hwid();
            let c_user = CString::new(u_str.clone()).unwrap();
            let c_pass = CString::new(p_str.clone()).unwrap();
            let c_hwid = CString::new(hwid).unwrap();

            let mut s_buf = vec![0 as c_char; 64];
            let mut r_buf = vec![0 as c_char; 32];
            let mut e_buf = vec![0 as c_char; 64];
            let mut err_buf = vec![0 as c_char; 256];

            let ok = unsafe {
                starline_native_auth(
                    c_user.as_ptr(), c_pass.as_ptr(), c_hwid.as_ptr(),
                    s_buf.as_mut_ptr(), 64,
                    r_buf.as_mut_ptr(), 32,
                    e_buf.as_mut_ptr(), 64,
                    err_buf.as_mut_ptr(), 256,
                )
            };

            if ok {
                let sess = unsafe { CStr::from_ptr(s_buf.as_ptr()).to_string_lossy().to_string() };
                let role = unsafe { CStr::from_ptr(r_buf.as_ptr()).to_string_lossy().to_string() };
                let exp = unsafe { CStr::from_ptr(e_buf.as_ptr()).to_string_lossy().to_string() };

                *session_token.lock().unwrap() = sess;
                *current_username.lock().unwrap() = u_str.clone();

                if remember {
                    let mut tok_buf = vec![0 as c_char; 512];
                    unsafe {
                        if starline_native_encode_token(c_user.as_ptr(), c_pass.as_ptr(), tok_buf.as_mut_ptr(), 512) {
                            starline_native_save_token(tok_buf.as_ptr());
                        }
                    }
                } else {
                    unsafe { starline_native_clear_token(); }
                }

                apply_user_state(&ui, &u_str, &role, &exp);
                ui.set_auth_msg("".into());
                ui.set_active_view(1);
                append_log(&ui, "登录", &format!("登录成功: {} ({})", u_str, role));
            } else {
                let err = unsafe { CStr::from_ptr(err_buf.as_ptr()).to_string_lossy().to_string() };
                ui.set_auth_msg_is_error(true);
                ui.set_auth_msg(err.into());
            }
        });
    }

    // 回调 2: 注册
    {
        let ui_weak = ui_handle.clone();
        ui.on_register_requested(move || {
            let ui = ui_weak.unwrap();
            let u_str = ui.get_reg_user().trim().to_string();
            let p_str = ui.get_reg_pass().to_string();
            let p_confirm = ui.get_reg_pass_confirm().to_string();

            if u_str.len() < 3 || u_str.len() > 16 {
                ui.set_auth_msg_is_error(true);
                ui.set_auth_msg("用户名须为 3-16 位字母、数字或下划线".into());
                return;
            }
            if p_str.len() < 6 || p_str.len() > 32 {
                ui.set_auth_msg_is_error(true);
                ui.set_auth_msg("密码长度须为 6-32 位".into());
                return;
            }
            if p_str != p_confirm {
                ui.set_auth_msg_is_error(true);
                ui.set_auth_msg("两次输入的密码不一致".into());
                return;
            }

            let c_user = CString::new(u_str.clone()).unwrap();
            let c_pass = CString::new(p_str.clone()).unwrap();
            let mut err_buf = vec![0 as c_char; 256];

            let ok = unsafe { starline_native_register(c_user.as_ptr(), c_pass.as_ptr(), err_buf.as_mut_ptr(), 256) };

            if ok {
                ui.set_auth_msg_is_error(false);
                ui.set_auth_msg("注册成功，请登录".into());
                ui.set_login_user(u_str.into());
                ui.set_login_pass(p_str.into());
                ui.set_auth_tab(0);
            } else {
                let err = unsafe { CStr::from_ptr(err_buf.as_ptr()).to_string_lossy().to_string() };
                ui.set_auth_msg_is_error(true);
                ui.set_auth_msg(err.into());
            }
        });
    }

    // 回调 3: 退出登录
    {
        let ui_weak = ui_handle.clone();
        let session_token = session_token.clone();
        let current_username = current_username.clone();

        ui.on_logout_requested(move || {
            let ui = ui_weak.unwrap();
            *session_token.lock().unwrap() = String::new();
            *current_username.lock().unwrap() = String::new();
            unsafe { starline_native_clear_token(); }

            ui.set_has_avatar(false);
            ui.set_active_view(0);
            ui.set_sidebar_tab(0);
            ui.set_auth_msg("".into());
        });
    }

    // 回调 4: 卡密激活
    {
        let ui_weak = ui_handle.clone();
        let session_token = session_token.clone();

        ui.on_card_activate_requested(move || {
            let ui = ui_weak.unwrap();
            let key = ui.get_card_key_input().trim().to_string();
            if key.is_empty() {
                ui.set_card_msg_is_error(true);
                ui.set_card_msg("请输入卡密".into());
                return;
            }

            let sess = session_token.lock().unwrap().clone();
            let c_sess = CString::new(sess).unwrap();
            let c_key = CString::new(key.clone()).unwrap();

            let mut exp_buf = vec![0 as c_char; 64];
            let mut err_buf = vec![0 as c_char; 256];

            let ok = unsafe {
                starline_native_card_activate(
                    c_sess.as_ptr(), c_key.as_ptr(),
                    exp_buf.as_mut_ptr(), 64,
                    err_buf.as_mut_ptr(), 256,
                )
            };

            if ok {
                let exp = unsafe { CStr::from_ptr(exp_buf.as_ptr()).to_string_lossy().to_string() };
                let (rem_text, active) = format_remaining_time(&exp);
                ui.set_current_expires(exp.clone().into());
                ui.set_remaining_time_text(rem_text.clone().into());
                ui.set_subscription_active(active);
                ui.set_card_msg_is_error(false);
                ui.set_card_msg(format!("激活成功，剩余时长: {}", rem_text).into());
                ui.set_card_key_input("".into());
                append_log(&ui, "卡密", &format!("卡密激活成功，到期时间: {}", exp));
            } else {
                let err = unsafe { CStr::from_ptr(err_buf.as_ptr()).to_string_lossy().to_string() };
                ui.set_card_msg_is_error(true);
                ui.set_card_msg(err.into());
            }
        });
    }

    // 回调 5: 修改密码
    {
        let ui_weak = ui_handle.clone();
        let session_token = session_token.clone();

        ui.on_change_password_requested(move || {
            let ui = ui_weak.unwrap();
            let old_p = ui.get_pwd_old_input().to_string();
            let new_p = ui.get_pwd_new_input().to_string();
            let conf_p = ui.get_pwd_confirm_input().to_string();

            if old_p.is_empty() || new_p.is_empty() {
                ui.set_pwd_msg_is_error(true);
                ui.set_pwd_msg("请输入原密码和新密码".into());
                return;
            }
            if new_p.len() < 6 || new_p.len() > 32 {
                ui.set_pwd_msg_is_error(true);
                ui.set_pwd_msg("新密码长度须为 6-32 位".into());
                return;
            }
            if new_p != conf_p {
                ui.set_pwd_msg_is_error(true);
                ui.set_pwd_msg("两次输入的新密码不一致".into());
                return;
            }

            let sess = session_token.lock().unwrap().clone();
            let c_sess = CString::new(sess).unwrap();
            let c_old = CString::new(old_p).unwrap();
            let c_new = CString::new(new_p).unwrap();

            let mut err_buf = vec![0 as c_char; 256];
            let ok = unsafe {
                starline_native_change_password(
                    c_sess.as_ptr(), c_old.as_ptr(), c_new.as_ptr(),
                    err_buf.as_mut_ptr(), 256,
                )
            };

            if ok {
                ui.set_pwd_msg_is_error(false);
                ui.set_pwd_msg("密码已更新".into());
                ui.set_pwd_old_input("".into());
                ui.set_pwd_new_input("".into());
                ui.set_pwd_confirm_input("".into());
                append_log(&ui, "账号", "密码修改成功");
            } else {
                let err = unsafe { CStr::from_ptr(err_buf.as_ptr()).to_string_lossy().to_string() };
                ui.set_pwd_msg_is_error(true);
                ui.set_pwd_msg(err.into());
            }
        });
    }

    // 回调 6: 注入
    {
        let ui_weak = ui_handle.clone();
        let session_token = session_token.clone();
        let current_username = current_username.clone();
        let last_found_pid = last_found_pid.clone();

        ui.on_inject_requested(move || {
            let pid = *last_found_pid.lock().unwrap();
            if pid == 0 || GLOBAL_INJECTING.load(Ordering::SeqCst) {
                return;
            }

            GLOBAL_INJECTING.store(true, Ordering::SeqCst);
            GLOBAL_PROGRESS.store(10, Ordering::SeqCst);

            let sess = session_token.lock().unwrap().clone();
            let user = current_username.lock().unwrap().clone();
            let ui_clone = ui_weak.clone();

            std::thread::spawn(move || {
                let c_sess = CString::new(sess).unwrap();
                let c_user = CString::new(user).unwrap();
                let mut err_buf = vec![0 as c_char; 512];

                let ok = unsafe {
                    starline_native_download_and_inject(
                        pid as c_ulong,
                        c_sess.as_ptr(),
                        c_user.as_ptr(),
                        progress_trampoline,
                        err_buf.as_mut_ptr(), 512,
                    )
                };

                let err_msg = if !ok {
                    unsafe { CStr::from_ptr(err_buf.as_ptr()).to_string_lossy().to_string() }
                } else {
                    String::new()
                };

                GLOBAL_INJECTING.store(false, Ordering::SeqCst);

                let _ = slint::invoke_from_event_loop(move || {
                    if let Some(ui) = ui_clone.upgrade() {
                        ui.set_is_injecting(false);
                        if ok {
                            GLOBAL_INJECTED.store(true, Ordering::SeqCst);
                            ui.set_inject_progress(100);
                            ui.set_inject_status_text("注入完成".into());
                            append_log(&ui, "注入", &format!("DLL 注入成功 (PID: {})", pid));
                        } else {
                            ui.set_inject_progress(0);
                            ui.set_inject_status_text(format!("失败: {}", err_msg).into());
                            append_log(&ui, "错误", &format!("注入失败: {}", err_msg));
                        }
                    }
                });
            });
        });
    }

    // 定时器: 每秒扫描进程 + 每 30 秒心跳保活与剩余时长刷新
    let poll_timer = slint::Timer::default();
    {
        let ui_weak = ui_handle.clone();
        let last_found_pid = last_found_pid.clone();
        let session_token = session_token.clone();
        let mut heartbeat_counter = 0u32;

        poll_timer.start(slint::TimerMode::Repeated, Duration::from_millis(1000), move || {
            let Some(ui) = ui_weak.upgrade() else { return; };

            if GLOBAL_INJECTING.load(Ordering::SeqCst) {
                let prog = GLOBAL_PROGRESS.load(Ordering::SeqCst);
                ui.set_inject_progress(prog as i32);
                ui.set_is_injecting(true);
                ui.set_inject_status_text(format!("处理中 ({}%)", prog).into());
            }

            if ui.get_active_view() == 1 {
                let mut name_buf = vec![0 as c_char; 128];
                let pid = unsafe { starline_native_find_minecraft(name_buf.as_mut_ptr(), 128) };

                if pid != 0 {
                    let old_pid = *last_found_pid.lock().unwrap();
                    *last_found_pid.lock().unwrap() = pid as u32;

                    let name = unsafe { CStr::from_ptr(name_buf.as_ptr()).to_string_lossy().to_string() };
                    ui.set_game_detected(true);
                    ui.set_game_process_text(format!("{} (PID: {})", name, pid).into());

                    if old_pid != pid as u32 {
                        append_log(&ui, "进程", &format!("检测到游戏进程 PID: {}", pid));
                        if ui.get_auto_inject() && !GLOBAL_INJECTED.load(Ordering::SeqCst) {
                            ui.invoke_inject_requested();
                        }
                    }
                } else {
                    *last_found_pid.lock().unwrap() = 0;
                    ui.set_game_detected(false);
                    ui.set_game_process_text("等待游戏进程启动".into());
                    GLOBAL_INJECTED.store(false, Ordering::SeqCst);
                }

                // 每 30 秒发送心跳保活并刷新剩余时长
                heartbeat_counter += 1;
                if heartbeat_counter >= 30 {
                    heartbeat_counter = 0;
                    let sess = session_token.lock().unwrap().clone();
                    if !sess.is_empty() {
                        if let Ok(c_sess) = CString::new(sess) {
                            let mut exp_buf = vec![0 as c_char; 64];
                            let mut users_buf = vec![0 as c_char; 256];
                            let mut err_buf = vec![0 as c_char; 256];

                            let ok = unsafe {
                                starline_native_heartbeat(
                                    c_sess.as_ptr(), std::ptr::null(),
                                    exp_buf.as_mut_ptr(), 64,
                                    users_buf.as_mut_ptr(), 256,
                                    err_buf.as_mut_ptr(), 256,
                                )
                            };
                            if ok {
                                let exp = unsafe { CStr::from_ptr(exp_buf.as_ptr()).to_string_lossy().to_string() };
                                let (rem_text, active) = format_remaining_time(&exp);
                                ui.set_current_expires(exp.into());
                                ui.set_remaining_time_text(rem_text.into());
                                ui.set_subscription_active(active);
                            }
                        }
                    }
                }
            }
        });
    }

    ui.run()
}
