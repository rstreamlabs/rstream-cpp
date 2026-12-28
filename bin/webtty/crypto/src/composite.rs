// See LICENSE file in the project root for license information.

//! RFC 10073 ML-DSA-65 / ECDSA P-384 with SHA-512 pre-hashing.

use super::{Input, Output, checked};
use getrandom::SysRng;
use ml_dsa::{Generate, Keypair, MlDsa65, Seed, Signer, Verifier};
use p384::ecdsa::{Signature, SigningKey, VerifyingKey};
use sha2::{Digest, Sha256, Sha512};
use zeroize::Zeroizing;

const PREFIX: &[u8] = b"CompositeAlgorithmSignatures2025";
const LABEL: &[u8] = b"COMPSIG-MLDSA65-ECDSA-P384-SHA512";
const CONTEXT: &[u8] = b"rstream-webtty-v1";
const ID_DOMAIN: &[u8] = b"rstream-webtty-signing-key-id-v1";
const PQ_PUBLIC_SIZE: usize = 1952;
const PUBLIC_SIZE: usize = PQ_PUBLIC_SIZE + 97;
const PQ_SIGNATURE_SIZE: usize = 3309;
const MAX_SIGNATURE_SIZE: usize = PQ_SIGNATURE_SIZE + 104;
const EC_HEADER: &[u8] = &[0x30, 0x3e, 0x02, 0x01, 0x01, 0x04, 0x30];
const EC_CURVE: &[u8] = &[0xa0, 0x07, 0x06, 0x05, 0x2b, 0x81, 0x04, 0x00, 0x22];

type PrivatePair = (ml_dsa::SigningKey<MlDsa65>, SigningKey);
type PublicPair = (ml_dsa::VerifyingKey<MlDsa65>, VerifyingKey);

fn private_key(raw: &[u8]) -> Option<PrivatePair> {
    if raw.len() != 96 || !raw[32..].starts_with(EC_HEADER) || !raw.ends_with(EC_CURVE) {
        return None;
    }
    let seed: &Seed = raw[..32].try_into().ok()?;
    Some((
        ml_dsa::SigningKey::from_seed(seed),
        SigningKey::from_slice(&raw[39..87]).ok()?,
    ))
}

fn public_bytes(keys: &PrivatePair) -> Vec<u8> {
    let mut raw = Vec::with_capacity(PUBLIC_SIZE);
    raw.extend_from_slice(&keys.0.verifying_key().encode());
    raw.extend_from_slice(keys.1.verifying_key().to_sec1_point(false).as_bytes());
    raw
}

fn public_key(raw: &[u8]) -> Option<PublicPair> {
    if raw.len() != PUBLIC_SIZE || raw[PQ_PUBLIC_SIZE] != 4 {
        return None;
    }
    Some((
        ml_dsa::VerifyingKey::decode(raw[..PQ_PUBLIC_SIZE].try_into().ok()?),
        VerifyingKey::from_sec1_bytes(&raw[PQ_PUBLIC_SIZE..]).ok()?,
    ))
}

fn representative(public: &[u8], digest: &[u8]) -> Option<Vec<u8>> {
    if digest.len() != 32 {
        return None;
    }
    let id = Sha256::new()
        .chain_update(ID_DOMAIN)
        .chain_update(public)
        .finalize();
    let prehash = Sha512::new()
        .chain_update(id)
        .chain_update(digest)
        .finalize();
    Some([PREFIX, LABEL, &[CONTEXT.len() as u8], CONTEXT, &prehash].concat())
}

/// # Safety
/// All buffers must satisfy the parent module's lifetime and size contract.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn rstream_webtty_composite_generate(private: Output) -> i32 {
    checked(|| {
        let mut secret = Zeroizing::new([0u8; 96]);
        getrandom::fill(&mut secret[..32]).ok()?;
        secret[32..39].copy_from_slice(EC_HEADER);
        secret[39..87].copy_from_slice(&Zeroizing::new(SigningKey::generate().to_bytes()));
        secret[87..].copy_from_slice(EC_CURVE);
        private.write(&*secret)
    })
}

/// # Safety
/// All buffers must satisfy the parent module's lifetime and size contract.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn rstream_webtty_composite_public(private: Input, public: Output) -> i32 {
    checked(|| public.write(&public_bytes(&private_key(private.bytes()?)?)))
}

/// # Safety
/// All buffers must satisfy the parent module's lifetime and size contract.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn rstream_webtty_composite_validate(public: Input) -> i32 {
    checked(|| public_key(public.bytes()?).map(|_| ()))
}

/// # Safety
/// All buffers must satisfy the parent module's lifetime and size contract.
/// The output buffer must hold MAX_SIGNATURE_SIZE octets.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn rstream_webtty_composite_sign(
    private: Input,
    public: Input,
    digest: Input,
    output: Output,
) -> i32 {
    std::panic::catch_unwind(|| {
        if output.len != MAX_SIGNATURE_SIZE {
            return None;
        }
        let keys = private_key(private.bytes()?)?;
        let pk = public.bytes()?;
        if public_bytes(&keys) != pk {
            return None;
        }
        let message = representative(pk, digest.bytes()?)?;
        let pq = keys
            .0
            .expanded_key()
            .sign_randomized(&message, LABEL, &mut SysRng)
            .ok()?;
        let ec: Signature = keys.1.try_sign(&message).ok()?;
        let signature = [pq.encode().as_slice(), ec.to_der().as_bytes()].concat();
        if signature.len() > output.len {
            return None;
        }
        let size = signature.len();
        Output {
            ptr: output.ptr,
            len: size,
        }
        .write(&signature)?;
        i32::try_from(size).ok()
    })
    .ok()
    .flatten()
    .unwrap_or(0)
}

/// # Safety
/// All buffers must satisfy the parent module's lifetime and size contract.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn rstream_webtty_composite_verify(
    public: Input,
    digest: Input,
    signature: Input,
) -> i32 {
    checked(|| {
        let pk = public.bytes()?;
        let message = representative(pk, digest.bytes()?)?;
        verify(pk, &message, signature)
    })
}

/// # Safety
/// All buffers must satisfy the parent module's lifetime and size contract.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn rstream_workspace_composite_verify(
    public: Input,
    payload: Input,
    signature: Input,
) -> i32 {
    checked(|| {
        const DOMAIN: &[u8] = b"rstream-workspace-v2";
        let digest = Sha512::digest(payload.bytes()?);
        let message = [PREFIX, LABEL, &[DOMAIN.len() as u8], DOMAIN, &digest].concat();
        verify(public.bytes()?, &message, signature)
    })
}

fn verify(public: &[u8], message: &[u8], signature: Input) -> Option<()> {
    if signature.len <= PQ_SIGNATURE_SIZE || signature.len > MAX_SIGNATURE_SIZE {
        return None;
    }
    let keys = public_key(public)?;
    let (first, second) = signature.bytes()?.split_at(PQ_SIGNATURE_SIZE);
    let ec = Signature::from_der(second).ok()?;
    keys.1.verify(message, &ec).ok()?;
    let pq = ml_dsa::Signature::try_from(first).ok()?;
    keys.0
        .verify_with_context(message, LABEL, &pq)
        .then_some(())
}
