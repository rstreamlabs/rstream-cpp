// See LICENSE file in the project root for license information.

//! WebTTY's native key envelope provider. No Rust allocation crosses this boundary.
//! The caller owns all buffers. Inputs must stay readable and destinations
//! must be writable and disjoint for the duration of a call.

mod composite;

use hpke::aead::AesGcm256;
use hpke::kdf::HkdfSha256;
use hpke::kem::XWingRejectNonContrib as XWing;
use hpke::{Deserializable, Kem, OpModeR, OpModeS, Serializable};
use std::panic::catch_unwind;
use std::slice;
use zeroize::Zeroizing;

const _: () = assert!(XWing::KEM_ID == 0x647a);
const SESSION_KEY_SIZE: usize = 32;

#[repr(C)]
pub struct Input {
    ptr: *const u8,
    len: usize,
}

#[repr(C)]
pub struct Output {
    ptr: *mut u8,
    len: usize,
}

impl Input {
    fn bytes(&self) -> Option<&[u8]> {
        if self.ptr.is_null() || self.len > isize::MAX as usize {
            return None;
        }
        // SAFETY: Input is constructed from a live byte vector by the caller.
        Some(unsafe { slice::from_raw_parts(self.ptr, self.len) })
    }
}

impl Output {
    fn write(self, bytes: &[u8]) -> Option<()> {
        if self.ptr.is_null() || self.len != bytes.len() {
            return None;
        }
        // SAFETY: The caller reserves exactly len disjoint, writable bytes.
        unsafe { self.ptr.copy_from_nonoverlapping(bytes.as_ptr(), self.len) }
        Some(())
    }
}

fn checked(f: impl FnOnce() -> Option<()> + std::panic::UnwindSafe) -> i32 {
    i32::from(matches!(catch_unwind(f), Ok(Some(()))))
}

/// # Safety
/// All buffers must satisfy the module's lifetime and size contract.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn rstream_webtty_xwing_public(seed: Input, public: Output) -> i32 {
    checked(|| {
        let sk = <XWing as Kem>::PrivateKey::from_bytes(seed.bytes()?).ok()?;
        public.write(&XWing::sk_to_pk(&sk).to_bytes())
    })
}

/// # Safety
/// All buffers must satisfy the module's lifetime and size contract.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn rstream_webtty_xwing_seal(
    public: Input,
    info: Input,
    aad: Input,
    key: Input,
    enc: Output,
    wrapped: Output,
) -> i32 {
    checked(|| {
        if key.len != SESSION_KEY_SIZE {
            return None;
        }
        let pk = <XWing as Kem>::PublicKey::from_bytes(public.bytes()?).ok()?;
        let (encapped, ciphertext) = hpke::single_shot_seal::<AesGcm256, HkdfSha256, XWing>(
            &OpModeS::Base,
            &pk,
            info.bytes()?,
            key.bytes()?,
            aad.bytes()?,
        )
        .ok()?;
        enc.write(&encapped.to_bytes())?;
        wrapped.write(&ciphertext)
    })
}

/// # Safety
/// All buffers must satisfy the module's lifetime and size contract.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn rstream_webtty_xwing_open(
    seed: Input,
    enc: Input,
    info: Input,
    aad: Input,
    wrapped: Input,
    key: Output,
) -> i32 {
    checked(|| {
        if wrapped.len != SESSION_KEY_SIZE + 16 || key.len != SESSION_KEY_SIZE {
            return None;
        }
        let sk = <XWing as Kem>::PrivateKey::from_bytes(seed.bytes()?).ok()?;
        let encapsulation = <XWing as Kem>::EncappedKey::from_bytes(enc.bytes()?).ok()?;
        let plaintext = Zeroizing::new(
            hpke::single_shot_open::<AesGcm256, HkdfSha256, XWing>(
                &OpModeR::Base,
                &sk,
                &encapsulation,
                info.bytes()?,
                wrapped.bytes()?,
                aad.bytes()?,
            )
            .ok()?,
        );
        key.write(&plaintext)
    })
}

use aes_gcm::aead::{Aead, Generate, KeyInit, Payload};
use aes_gcm::{Aes256Gcm, Nonce};
use p256::elliptic_curve::sec1::ToSec1Point;
use p256::{PublicKey, SecretKey};

fn wrapping_cipher(private: &SecretKey, public: &[u8], info: &[u8]) -> Option<Aes256Gcm> {
    if public.len() != 65 || public[0] != 4 {
        return None;
    }
    let peer = PublicKey::from_sec1_bytes(public).ok()?;
    let shared = p256::ecdh::diffie_hellman(private.to_nonzero_scalar(), peer.as_affine());
    let mut key = Zeroizing::new([0u8; SESSION_KEY_SIZE]);
    hkdf::Hkdf::<sha2::Sha256>::new(None, shared.raw_secret_bytes())
        .expand(info, &mut *key)
        .ok()?;
    Aes256Gcm::new_from_slice(&*key).ok()
}

/// # Safety
/// All buffers must satisfy the module's lifetime and size contract.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn rstream_webtty_p256_generate(secret: Output) -> i32 {
    checked(|| secret.write(&Zeroizing::new(SecretKey::generate().to_bytes())))
}

/// # Safety
/// All buffers must satisfy the module's lifetime and size contract.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn rstream_webtty_p256_public(secret: Input, public: Output) -> i32 {
    checked(|| {
        let sk = SecretKey::from_slice(secret.bytes()?).ok()?;
        public.write(sk.public_key().to_sec1_point(false).as_bytes())
    })
}

/// # Safety
/// All buffers must satisfy the module's lifetime and size contract.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn rstream_webtty_p256_seal(
    public: Input,
    info: Input,
    aad: Input,
    key: Input,
    enc: Output,
    wrapped: Output,
) -> i32 {
    checked(|| {
        if key.len != SESSION_KEY_SIZE {
            return None;
        }
        let ephemeral = SecretKey::generate();
        let cipher = wrapping_cipher(&ephemeral, public.bytes()?, info.bytes()?)?;
        let nonce = Nonce::generate();
        let payload = Payload {
            msg: key.bytes()?,
            aad: aad.bytes()?,
        };
        let ciphertext = cipher.encrypt(&nonce, payload).ok()?;
        enc.write(ephemeral.public_key().to_sec1_point(false).as_bytes())?;
        wrapped.write(&[nonce.as_slice(), &ciphertext].concat())
    })
}

/// # Safety
/// All buffers must satisfy the module's lifetime and size contract.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn rstream_webtty_p256_open(
    secret: Input,
    enc: Input,
    info: Input,
    aad: Input,
    wrapped: Input,
    key: Output,
) -> i32 {
    checked(|| {
        if wrapped.len != 12 + SESSION_KEY_SIZE + 16 || key.len != SESSION_KEY_SIZE {
            return None;
        }
        let sk = SecretKey::from_slice(secret.bytes()?).ok()?;
        let cipher = wrapping_cipher(&sk, enc.bytes()?, info.bytes()?)?;
        let (nonce, msg) = wrapped.bytes()?.split_at(12);
        let plaintext = Zeroizing::new(
            cipher
                .decrypt(
                    nonce.try_into().ok()?,
                    Payload {
                        msg,
                        aad: aad.bytes()?,
                    },
                )
                .ok()?,
        );
        key.write(&plaintext)
    })
}

/// # Safety
/// All buffers must satisfy the module's lifetime and size contract.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn rstream_webtty_valid_public(suite: u32, public: Input) -> i32 {
    checked(|| {
        let bytes = public.bytes()?;
        match suite {
            4 => {
                <XWing as Kem>::PublicKey::from_bytes(bytes).ok()?;
            }
            3 if bytes.len() == 65 => {
                PublicKey::from_sec1_bytes(bytes).ok()?;
            }
            _ => return None,
        }
        Some(())
    })
}
