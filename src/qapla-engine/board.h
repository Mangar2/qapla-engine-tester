/**
 * @license
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.

 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.

 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 *
 * @author Volker Böhm
 * @copyright Copyright (c) 2021 Volker Böhm
 * @Overview
 * Implements basic algorithms
 * doMove
 * undoMove
 */

#pragma once

#include "types.h"
#include "move.h"
#include "boardstate.h"
#include "piecesignature.h"
#include "materialbalance.h"
#include "pst.h"

namespace QaplaBasics {

	class Board {
	public:
		Board();
		/**
		 * Sets a move on the board
		 */
		void doMove(Move move);
		void updateStateOnDoMove(Square departure, Square destination);

		/**
		 * Updates the board state for a castle: side to move, ep, castling rights, halfmove clock. A castle is
		 * never a capture, even when the own rook stands on the king's target (Chess960).
		 */
		void updateStateOnCastle(Square kingStart);

		/*
		 * Undoes a previously made move on the move
		 * @param move move previously made
		 * @param boardState a stored state from the board before doing the move incl. EP-Position
		 */
		void undoMove(Move move, BoardState boardState);
		void clear();
		/**
		 * Checks if the board is in a valid state
		 */
		[[nodiscard]] bool isValidPosition() const;
		auto operator[](Square square) const { return _board[square]; }
		[[nodiscard]] auto isWhiteToMove() const { return _whiteToMove; }
		void setWhiteToMove(bool whiteToMove) { _whiteToMove = whiteToMove; }

		/**
		 * Checks, if two positions are identical
		 */
		[[nodiscard]] constexpr bool isIdenticalPosition(const Board& boardToCompare) const {
			return _whiteToMove == boardToCompare._whiteToMove && _board == boardToCompare._board;
		}

		/**
		 * Creates a symetric board exchanging black/white side
		 */
		void setToSymetricBoard(const Board& board);

		/**
		 * Sets a nullmove on the board. A nullmove is a non legal chess move where the 
		 * person to move does nothing and hand over the moving right to the opponent.
		 */
		void doNullmove() {
			clearEP();
			setWhiteToMove(!isWhiteToMove());
		}

		/*
		 * Undoes a previously made nullmove
		 * @param boardState a stored state from the board before doing the nullmove incl. EP-Position
		 */
		void undoNullmove(BoardState recentBoardState) {
			setWhiteToMove(!isWhiteToMove());
			_boardState = recentBoardState;
		}

		/**
		 * Sets a piece to the board adjusting all state variables
		 */
		void setPiece(Square square, Piece piece) {
			addPiece(square, piece);
			if (piece == WHITE_KING) {
				kingSquares[WHITE] = square;
			}
			if (piece == BLACK_KING) {
				kingSquares[BLACK] = square;
			}
		}

		/**
		 * Computes the hash value of the current board
		 * @returns board hash for the current position
		 */
		[[nodiscard]] uint64_t computeBoardHash() const {
			return _boardState.computeBoardHash() ^ HashConstants::COLOR_RANDOMS[static_cast<int32_t>(_whiteToMove)];
		}


		/**
		 * Gets the amount of half moves without pawn move or capture to implement the repetitive moves draw rule
		 * Note: the fen value is not included as there are no corresponding moves stored
		 */
		[[nodiscard]] constexpr uint32_t getHalfmovesWithoutPawnMoveOrCapture() const {
			return _boardState.halfmovesWithoutPawnMoveOrCapture;
		}

		/**
		 * Gets the amount of half moves without pawn move or capture including the start value from fen to implement
		 * the 50-moves-draw rule
		 */
		[[nodiscard]] constexpr uint32_t getTotalHalfmovesWithoutPawnMoveOrCapture() const {
			return _boardState.halfmovesWithoutPawnMoveOrCapture 
				+ _boardState.fenHalfmovesWithoutPawnMoveOrCapture;
		}

		/**
		 * Sets the number of half moves without pawn move or capture
		 */
		void setHalfmovesWithoutPawnMoveOrCapture(uint16_t number) {
			_boardState.halfmovesWithoutPawnMoveOrCapture = number;
		}

		/**
		 * Sets the number of half moves without pawn move or capture from initial fen
		 */
		void setFenHalfmovesWihtoutPawnMoveOrCapture(uint16_t number) {
			_boardState.fenHalfmovesWithoutPawnMoveOrCapture = number;
		}

		/**
		 * Is the position forced draw due to missing material (in any cases)?
		 * No side has any pawn, no side has more than either a Knight or a Bishop
		 */
		[[nodiscard]] auto drawDueToMissingMaterial() const {
			static const bitBoard_t WHITE_FIELDS = 0x55AA55AA55AA55AA;
			const bool whiteBishopOnWhiteField = (bitBoardsPiece[WHITE_BISHOP] & WHITE_FIELDS) != 0;
			const bool blackBishopOnWhiteField = (bitBoardsPiece[BLACK_BISHOP] & WHITE_FIELDS) != 0;
			const bool sameBishopColor = whiteBishopOnWhiteField == blackBishopOnWhiteField;
			return _pieceSignature.drawDueToMissingMaterial(sameBishopColor);
		}

		/**
		 * Checks if a side has enough material to mate
		 */
		template<Piece COLOR> auto hasEnoughMaterialToMate() const {
			return _pieceSignature.hasEnoughMaterialToMate<COLOR>();
		}

		/**
		 * Checks if a side has any material
		 */
		template<Piece COLOR> auto hasAnyMaterial() const {
			return _pieceSignature.hasAnyMaterial<COLOR>();
		}

		/**
		 * @return true, if side to move has more that pawns
		 */
		[[nodiscard]] auto hasMoreThanPawns() const {
			return isWhiteToMove() ? _pieceSignature.hasMoreThanPawns<WHITE>() : _pieceSignature.hasMoreThanPawns<BLACK>();
		}

		/**
		 * Computes if futility pruning should be applied based on the captured piece
		 */
		[[nodiscard]] auto doFutilityOnCapture(Piece capturedPiece) const {
			return _pieceSignature.doFutilityOnCapture(capturedPiece);
		}

		/**
		 * Gets the signature of all pieces
		 */
		[[nodiscard]] auto getPiecesSignature() const {
			return _pieceSignature.getPiecesSignature();
		}

		template <Piece COLOR>
		[[nodiscard]]	constexpr pieceSignature_t getPiecesSignature() const {
			return _pieceSignature.getSignature<COLOR>();
		}

		/**
		 * Gets a static piece value (Queen = 9, Rook = 5, Bishop & Knight = 3, >= 3 Pawns = 1)
		 * The pawns are not really counted.
		 */
		template <Piece COLOR>
		auto getStaticPiecesValue() const { return _pieceSignature.getStaticPiecesValue<COLOR>(); }

		/**
		 * Gets the absolute value of a piece
		 */
		[[nodiscard]] auto getAbsolutePieceValue(Piece piece) const {
			return _materialBalance.getAbsolutePieceValue(piece);
		}

		/**
		 * Gets the value of a piece
		 */
		[[nodiscard]] auto getPieceValue(Piece piece) const {
			return _materialBalance.getPieceValue(piece);
		}

		/**
		 * Gets the value of a piece used for move ordering
		 */
		[[nodiscard]] auto getPieceValueForMoveSorting(Piece piece) const {
			return MaterialBalance::getPieceValueForMoveSorting(piece);
		}

		/**
		 * Gets the material balance value of the board
		 */
		[[nodiscard]] auto getMaterialValue() const {
			return _materialBalance.getMaterialValue();
		}

		[[nodiscard]] const auto& getPieceValues() const {
			return _materialBalance.getPieceValues();
		}

		/**
		 * Gets the material balance value of the board
		 */
		[[nodiscard]] auto getMaterialAndPSTValue() const {
			return _materialBalance.getMaterialValue() + _pstBonus;
		}

		/**
		 * Get the piece square table bonus
		 */
		[[nodiscard]] auto getPstBonus() const {
			return _pstBonus;
		}

		/**
		 * Debugging, recompute the piece square table bonus
		 */
		[[nodiscard]] auto computePstBonus() const {
			EvalValue bonus = 0;
			for (Square square = A1; square <= H8; ++square) {
				const auto piece = operator[](square);
				if (piece == NO_PIECE)
				{
					continue;
				}
				bonus += PST::getValue(square, piece);
			}
			return bonus;
		}

		/**
		 * Positive, if the player to move has a better position
		 */
		[[nodiscard]] auto getMaterialValue(bool whiteToMove) const {
			return whiteToMove ? getMaterialValue() : - getMaterialValue();
		}

		/**
		 * Returns true, if the side to move has any range piece
		 */
		[[nodiscard]] auto sideToMoveHasQueenRookBishop(bool whiteToMove) const {
			return _pieceSignature.sideToMoveHasQueenRookBishop(whiteToMove);
		}

		/**
		 * Gets the bitboard of a piece type
		 */
		[[nodiscard]] auto getPieceBB(Piece piece) const {
			return bitBoardsPiece[piece];
		}
		
		/**
		 * Gets the bitboard of a color
		 */
		template <Piece COLOR>
		[[nodiscard]] auto getPiecesOfOneColorBB() const { return bitBoardAllPiecesOfOneColor[COLOR]; }

		/**
		 * Gets the joint bitboard for all pieces
		 */
		[[nodiscard]] auto getAllPiecesBB() const { return bitBoardAllPieces; }

		/**
		 * Gets the square of the king
		 */
		template <Piece COLOR>
		[[nodiscard]] auto getKingSquare() const { return kingSquares[COLOR]; }

		/**
		 * Gets the start square of the king (the square castling starts from)
		 */
		template <Piece COLOR>
		[[nodiscard]] auto getKingStartSquare() const { return _kingStartSquare[COLOR]; }

		/**
		 * Gets the start square of the king rook
		 */
		template <Piece COLOR>
		[[nodiscard]] auto getKingRookStartSquare() const { return _kingRookStartSquare[COLOR]; }

		/**
		 * Gets the start square of the king rook
		 */
		template <Piece COLOR>
		[[nodiscard]] auto getQueenRookStartSquare() const { return _queenRookStartSquare[COLOR]; }

		[[nodiscard]] BoardState getBoardState() const { return _boardState; }

		/**
		 * Gets the board in Fen representation
		 */
		[[nodiscard]] std::string getFen(uint32_t halfmovesPlayed = 0) const;

		/**
		 * Prints the board as fen to std-out
		 */
		void printFen() const;

		/**
		 * Prints the board to std-out
		 */
		void print() const;

		/**
		 * Prints the pst values of the current board
		 */
		void printPst() const;

		[[nodiscard]] uint32_t getEvalVersion() const {
			return evalVersion;
		}
		void setEvalVersion(uint32_t version) { 
			evalVersion = version; 
		}

		[[nodiscard]] value_t getRandomBonus() const {
			return randomBonus;
		}
		void setRandomBonus(value_t bonus) {
			randomBonus = bonus;
		}

		/**
		 * Sets the capture square for an en passant move
		 */
		void setEP(Square destination) { _boardState.setEP(destination); }

		/**
		 * Clears the capture square for an en passant move
		 */
		void clearEP() { _boardState.clearEP(); }

		/**
		 * Gets the EP square
		 */
		[[nodiscard]] auto getEP() const {
			return _boardState.getEP();
		}

		/**
		 * Checks, if king side castling is allowed
		 */
		template <Piece COLOR>
		[[nodiscard]] bool isKingSideCastleAllowed() const {
			return _boardState.isKingSideCastleAllowed<COLOR>();
		}

		/**
		 * Checks, if queen side castling is allowed
		 */
		template <Piece COLOR>
		[[nodiscard]] bool isQueenSideCastleAllowed() const {
			return _boardState.isQueenSideCastleAllowed<COLOR>();
		}

		/**
		 * Enable/Disable castling right
		 */
		void setCastlingRight(Piece color, bool kingSide, bool allow) {
			_boardState.setCastlingRight(color, kingSide, allow);
		}

		/**
		 * Sets the start squares of king and rooks of one color, from which castling starts (Chess960), and rebuilds
		 * the castling rights mask. clear() sets them back to e1/h1/a1 and e8/h8/a8.
		 */
		void setCastlingStartSquares(Piece color, Square kingStart, Square kingRookStart, Square queenRookStart);

		/**
		 * True, if a start square of king or rooks differs from standard chess
		 */
		[[nodiscard]] bool isChess960Castling() const { return _isChess960Castling; }

		/**
		 * The square of the rook a castle moves: the king or queen rook start square of the moving color
		 */
		[[nodiscard]] Square getCastleRookStartSquare(Move castle) const;

		/**
		 * Gets the hash key for the pawn structure
		 */
		[[nodiscard]] hash_t getPawnHash() const {
			return _boardState.pawnHash;
		}

		void setStartHalfmoves(int32_t startHalfmoves) {
			_startHalfmoves = startHalfmoves;
		}

		[[nodiscard]] int32_t getStartHalfmoves() const {
			return _startHalfmoves;
		}

		/**
		 * Setup method to add a piece to the board.
		 * @param square The square to place the piece on.
		 * @param piece The piece to add.
		 */
		void setupAddPiece(Square square, Piece piece);

		/**
		 * Setup method to remove a piece from the board.
		 * @param square The square to remove the piece from.
		 */
		void setupRemovePiece(Square square);

		/**
		 * Gets the EP square for setup position, the internal representation is different
		 * @returns the square where the pawn moved to, not the capture square
		 */
		[[nodiscard]] Square getSetupEpSquare() const;

		/**
		 * Sets the EP square for setup position, the internal representation is different
		 * @param epSquare the square where the pawn moved to, not the capture square
		 */
		void setSetupEpSquare(Square epSquare);

	protected:
		std::array<Square, COLOR_COUNT> kingSquares;

		std::array<bitBoard_t, PIECE_AMOUNT> bitBoardsPiece;
		std::array<bitBoard_t, COLOR_COUNT> bitBoardAllPiecesOfOneColor;
		bitBoard_t bitBoardAllPieces;

	private:



		void initClearCastleMask();
		[[nodiscard]] bool validateCastlingRights() const;
		[[nodiscard]] bool validateEPSquare() const;
		[[nodiscard]] bool validatePieceCounts() const;
		[[nodiscard]] bool validatePawnRows() const;
		/**
		 * Clears the bitboards
		 */
		void clearBB() {
			bitBoardsPiece.fill(0);
			bitBoardAllPiecesOfOneColor.fill(0);
			bitBoardAllPieces = 0;
		}

		/**
		 * Moves a piece as part of a move
		 */
		void movePiece(Square fromSquare, Square toSquare);

		/**
		 * Remove current piece as part of a move
	  	 */
		void removePiece(Square square);

		/**
		 * Adds a piece as part of a move (for example for promotions)
		 */
		void addPiece(Square square, Piece pieceToAdd);


		/**
		 * Removes a piece from the bitboards
		 */
		void removePieceBB(Square squareOfPiece, Piece pieceToRemove) {
			bitBoard_t clearMask = ~(1ULL << squareOfPiece);
			bitBoardsPiece[pieceToRemove] &= clearMask;
			bitBoardAllPiecesOfOneColor[getPieceColor(pieceToRemove)] &= clearMask;
			bitBoardAllPieces &= clearMask;
		}

		/**
		 * Adds a piece to the bitboards
		 */
		void addPieceBB(Square squareOfPiece, Piece pieceToAdd) {
			bitBoard_t setMask = (1ULL << squareOfPiece);
			bitBoardsPiece[pieceToAdd] |= setMask;
			bitBoardAllPiecesOfOneColor[getPieceColor(pieceToAdd)] |= setMask;
			bitBoardAllPieces |= setMask;
		}

		/**
		 * Moves a piece on the bitboards
		 */
		void movePieceBB(Square departure, Square destination, Piece pieceToMove) {
			bitBoard_t moveMask = (1ULL << destination) + (1ULL << departure);
			bitBoardsPiece[pieceToMove] ^= moveMask;
			bitBoardAllPiecesOfOneColor[getPieceColor(pieceToMove)] ^= moveMask;
			bitBoardAllPieces ^= moveMask;
		}

		/**
		 * Checks that moving piece and captured piece of the move matches the board
		 */
		[[nodiscard]] bool assertMove(Move move) const;

		/**
		 * handles EP and Promotion
		 */
		void doMoveSpecialities(Move move);
		void undoMoveSpecialities(Move move);

		/**
		 * Executes a castle as one block: king and rook leave their start squares, then both are put on their targets.
		 * In Chess960 a start square can be a target, or the target of the other piece, so the ordinary move of the
		 * king onto its target cannot be used.
		 */
		void doCastleMove(Move move);

		/**
		 * Takes a castle back: king and rook leave their targets, then both are put back on their start squares
		 */
		void undoCastleMove(Move move);

		/**
		 * The castling rights field of the fen: KQkq, in Chess960 a rook file (X-FEN) for a rook that is not the
		 * outermost on its side of the king
		 */
		[[nodiscard]] std::string getCastlingFen() const;

		void printPst(Piece piece) const;


		value_t randomBonus = 0;
		uint32_t evalVersion = 0;
		EvalValue _pstBonus;
		PieceSignature _pieceSignature;
		MaterialBalance _materialBalance;

		// Amount of half moves played befor fen
		int32_t _startHalfmoves;
		// Current color to move
		bool _whiteToMove;	
		// Board properties put on the search stack
		BoardState _boardState;
		std::array<Piece, BOARD_SIZE> _board;

		// Chess 960 variables
		std::array<Square, 2> _kingStartSquare;
		std::array<Square, 2> _queenRookStartSquare;
		std::array<Square, 2> _kingRookStartSquare;
		std::array<uint16_t, static_cast<uint32_t>(BOARD_SIZE)> _clearCastleFlagMask;
		bool _isChess960Castling = false;
	};
}

